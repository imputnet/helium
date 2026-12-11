// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/utility/importer/chromium_cookie_importer.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/cstring_view.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "chrome/common/importer/importer_bridge.h"
#include "chrome/utility/importer/cookie_import_util.h"
#include "chrome/utility/importer/importer.h"
#include "chrome/utility/importer/source_decryptor.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "crypto/sha2.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_constants.h"
#include "net/cookies/cookie_partition_key.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "ui/base/page_transition_types.h"

namespace {

// These convert the values of Chromium's cookie database columns, see
// net/extras/sqlite/sqlite_persistent_cookie_store.cc.

net::CookiePriority ChromiumPriority(int value) {
  switch (value) {
    case 0:
      return net::COOKIE_PRIORITY_LOW;
    case 2:
      return net::COOKIE_PRIORITY_HIGH;
    default:
      return net::COOKIE_PRIORITY_MEDIUM;
  }
}

net::CookieSameSite ChromiumSameSite(int value) {
  switch (value) {
    case 0:
      return net::CookieSameSite::NO_RESTRICTION;
    case 1:
      return net::CookieSameSite::LAX_MODE;
    case 2:
      return net::CookieSameSite::STRICT_MODE;
    default:
      return net::CookieSameSite::UNSPECIFIED;
  }
}

net::CookieSourceScheme ChromiumSourceScheme(int value) {
  switch (value) {
    case 1:
      return net::CookieSourceScheme::kNonSecure;
    case 2:
      return net::CookieSourceScheme::kSecure;
    default:
      return net::CookieSourceScheme::kUnset;
  }
}

net::CookieSourceType ChromiumSourceType(int value) {
  switch (value) {
    case 1:
      return net::CookieSourceType::kHTTP;
    case 2:
      return net::CookieSourceType::kScript;
    default:
      return net::CookieSourceType::kOther;
  }
}

}  // namespace

void ImportChromiumCookies(const user_data_importer::SourceProfile& source,
                           ImporterBridge& bridge,
                           const Importer& importer) {
  // Count the pages the user visited the same way ChromeImporter's history
  // import does, rather than every row in |urls|, which also keeps bookmarked
  // pages after their visits are deleted.
  base::flat_set<std::string> visited_sites = importer::ReadVisitedSites(
      source.source_path.AppendASCII("History"),
      "SELECT DISTINCT u.url FROM urls u JOIN visits v ON u.id = v.url "
      "WHERE u.hidden = 0 AND (v.transition & ?) != 0 "
      "AND (v.transition & ?) NOT IN (?, ?, ?)",
      {ui::PAGE_TRANSITION_CHAIN_END, ui::PAGE_TRANSITION_CORE_MASK,
       ui::PAGE_TRANSITION_AUTO_SUBFRAME, ui::PAGE_TRANSITION_MANUAL_SUBFRAME,
       ui::PAGE_TRANSITION_KEYWORD_GENERATED});
  if (visited_sites.empty()) {
    return;
  }

  // Newer versions keep cookies in Network/, older ones next to History.
  base::FilePath path =
      source.source_path.AppendASCII("Network").AppendASCII("Cookies");
  if (!base::PathExists(path)) {
    path = source.source_path.AppendASCII("Cookies");
    if (!base::PathExists(path)) {
      return;
    }
  }

  importer::ScopedDatabaseCopy copy(path, sql::Database::Tag("Cookie"));
  if (copy.path().empty()) {
    return;
  }

  sql::Database db(sql::Database::Tag("Cookie"));
  if (!db.Open(copy.path())) {
    return;
  }

  // Since version 24, values start with a hash of the cookie's domain.
  bool has_domain_hash = false;
  {
    sql::Statement version(
        db.GetUniqueStatement("SELECT value FROM meta WHERE key = 'version'"));
    has_domain_hash = version.Step() && version.ColumnInt(0) >= 24;
  }

  // Before version 23, Chromium didn't store whether a partitioned cookie was
  // set under a cross-site ancestor. Work it out like the cookie store's
  // migration to version 23 did, from whether its domain contains the
  // top-level site.
  static constexpr base::cstring_view kCrossSiteAncestorFromSites =
      "CASE WHEN INSTR(top_frame_site_key, '://') > 0 AND host_key LIKE '%' || "
      "SUBSTR(top_frame_site_key, INSTR(top_frame_site_key, '://') + 3) || "
      "'%' THEN 0 ELSE 1 END";
  const bool has_top_frame_site =
      db.DoesColumnExist("cookies", "top_frame_site_key");

  // Columns that older Chromium versions don't have yet, and the values the
  // cookie store assumes when they're missing.
  const std::pair<base::cstring_view, base::cstring_view> optional_columns[] = {
      {"top_frame_site_key", "''"},
      {"has_cross_site_ancestor", has_top_frame_site
                                      ? kCrossSiteAncestorFromSites
                                      : base::cstring_view("0")},
      {"source_scheme", "0"},
      {"source_port", "-1"},
      {"last_update_utc", "0"},
      {"source_type", "0"},
  };
  std::string query =
      "SELECT host_key, name, value, encrypted_value, path, creation_utc, "
      "expires_utc, last_access_utc, is_secure, is_httponly, is_persistent, "
      "priority, samesite";
  for (const auto& [column, fallback] : optional_columns) {
    base::StrAppend(
        &query,
        {", ", db.DoesColumnExist("cookies", column) ? column : fallback});
  }
  query += " FROM cookies";
  sql::Statement statement(db.GetUniqueStatement(query));

  const base::Time now = base::Time::Now();
  std::vector<net::CanonicalCookie> cookies;
  while (statement.Step() && !importer.cancelled()) {
    std::string domain = statement.ColumnString(0);
    const bool persistent = statement.ColumnBool(10);
    const base::Time expiry =
        persistent ? statement.ColumnTime(6) : base::Time();
    if (persistent && expiry <= now) {
      continue;
    }

    auto partition_key = net::CookiePartitionKey::FromStorage(
        statement.ColumnString(13), statement.ColumnBool(14));
    if (!partition_key.has_value()) {
      continue;
    }

    // A partitioned cookie belongs to the site the user visited, rather than
    // to the embedded site that set it.
    const std::string site =
        partition_key.value()
            ? importer::GetSite(partition_key.value()->site().GetURL().host())
            : importer::GetSite(domain);
    if (!visited_sites.contains(site)) {
      continue;
    }

    std::string value = statement.ColumnString(2);
    const std::string encrypted = statement.ColumnBlobAsString(3);
    if (!encrypted.empty()) {
      std::optional<std::string> decrypted = DecryptSourceValue(
          encrypted, source.encryption_keys,
          has_domain_hash ? crypto::SHA256HashString(domain) : std::string());
      if (!decrypted) {
        continue;
      }
      value = std::move(*decrypted);
    }

    std::unique_ptr<net::CanonicalCookie> cookie =
        net::CanonicalCookie::FromStorage(
            /*name=*/statement.ColumnString(1), std::move(value),
            std::move(domain), /*path=*/statement.ColumnString(4),
            /*creation=*/statement.ColumnTime(5), expiry,
            /*last_access=*/statement.ColumnTime(7),
            /*last_update=*/statement.ColumnTime(17),
            /*secure=*/statement.ColumnBool(8),
            /*httponly=*/statement.ColumnBool(9),
            ChromiumSameSite(statement.ColumnInt(12)),
            ChromiumPriority(statement.ColumnInt(11)),
            std::move(partition_key.value()),
            ChromiumSourceScheme(statement.ColumnInt(15)),
            /*source_port=*/statement.ColumnInt(16),
            ChromiumSourceType(statement.ColumnInt(18)),
            net::CanonicalCookieFromStorageCallSite::
                kSqlitePersistentCookieStore);
    if (cookie) {
      cookies.push_back(std::move(*cookie));
    }
  }

  importer::AdjustCreationTimes(cookies);
  if (!cookies.empty() && !importer.cancelled()) {
    bridge.SetCookies(cookies);
  }
}
