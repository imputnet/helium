// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/utility/importer/firefox_cookie_importer.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "chrome/common/importer/importer_bridge.h"
#include "chrome/utility/importer/cookie_import_util.h"
#include "chrome/utility/importer/importer.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_constants.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/third_party/mozilla/url_parse.h"

namespace {

// Firefox uses 0 for SameSite=None and, since cookie schema 15, 256 for a
// missing attribute. Older versions used 0 for both, so only trust 0 for
// secure cookies, which are the only ones Chromium accepts SameSite=None on.
net::CookieSameSite FirefoxSameSite(int value, bool secure) {
  switch (value) {
    case 0:
      return secure ? net::CookieSameSite::NO_RESTRICTION
                    : net::CookieSameSite::UNSPECIFIED;
    case 1:
      return net::CookieSameSite::LAX_MODE;
    case 2:
      return net::CookieSameSite::STRICT_MODE;
    default:
      return net::CookieSameSite::UNSPECIFIED;
  }
}

// Firefox records every scheme that set or read a cookie.
net::CookieSourceScheme FirefoxSourceScheme(int scheme_map) {
  constexpr int kHttp = 1 << 0;
  constexpr int kHttps = 1 << 1;
  switch (scheme_map & (kHttp | kHttps)) {
    case kHttp:
      return net::CookieSourceScheme::kNonSecure;
    case kHttps:
      return net::CookieSourceScheme::kSecure;
    default:
      return net::CookieSourceScheme::kUnset;
  }
}

base::Time FirefoxMicroseconds(int64_t value) {
  return base::Time::UnixEpoch() + base::Microseconds(value);
}

}  // namespace

void ImportFirefoxCookies(const base::FilePath& profile_dir,
                          ImporterBridge& bridge,
                          const Importer& importer) {
  // Count the pages the user visited by following a link, typing or opening a
  // bookmark, as FirefoxImporter's history import does, and the pages that
  // redirects led to, rather than every place, which includes bookmarks.
  // Firefox hides the places it only visited embedded or as the source of a
  // redirect.
  base::flat_set<std::string> visited_sites = importer::ReadVisitedSites(
      profile_dir.AppendASCII("places.sqlite"),
      "SELECT DISTINCT h.url FROM moz_places h JOIN moz_historyvisits v "
      "ON h.id = v.place_id WHERE h.hidden = 0 AND v.visit_type IN "
      "(1, 2, 3, 5, 6)");
  if (visited_sites.empty()) {
    return;
  }

  const base::FilePath path = profile_dir.AppendASCII("cookies.sqlite");
  if (!base::PathExists(path)) {
    return;
  }

  importer::ScopedDatabaseCopy copy(path, sql::Database::Tag("Cookie"));
  if (copy.path().empty()) {
    return;
  }

  sql::Database db(sql::Database::Tag("Cookie"));
  if (!db.Open(copy.path())) {
    return;
  }

  // Cookie schema 16 (Firefox 142) stores expiry in milliseconds, not seconds.
  bool expiry_in_milliseconds = false;
  {
    sql::Statement version(db.GetUniqueStatement("PRAGMA user_version"));
    expiry_in_milliseconds = version.Step() && version.ColumnInt(0) >= 16;
  }

  const std::string query = base::StrCat({
      "SELECT host, name, value, path, expiry, lastAccessed, creationTime, "
      "isSecure, isHttpOnly, sameSite, originAttributes, ",
      db.DoesColumnExist("moz_cookies", "schemeMap") ? "schemeMap" : "0",
      " FROM moz_cookies",
  });
  sql::Statement statement(db.GetUniqueStatement(query));

  const base::Time now = base::Time::Now();
  std::vector<net::CanonicalCookie> cookies;
  while (statement.Step() && !importer.cancelled()) {
    // Skip cookies from containers and private windows, and third-party
    // cookies that Firefox keeps partitioned by the site they were set on.
    if (!statement.ColumnStringView(10).empty()) {
      continue;
    }

    std::string domain = statement.ColumnString(0);
    if (!visited_sites.contains(importer::GetSite(domain))) {
      continue;
    }

    const int64_t raw_expiry = statement.ColumnInt64(4);
    const base::Time expiry =
        expiry_in_milliseconds
            ? base::Time::FromMillisecondsSinceUnixEpoch(raw_expiry)
            : base::Time::FromSecondsSinceUnixEpoch(raw_expiry);
    if (expiry <= now) {
      continue;
    }

    const bool secure = statement.ColumnBool(7);
    const base::Time creation = FirefoxMicroseconds(statement.ColumnInt64(6));
    std::unique_ptr<net::CanonicalCookie> cookie =
        net::CanonicalCookie::FromStorage(
            /*name=*/statement.ColumnString(1),
            /*value=*/statement.ColumnString(2), std::move(domain),
            /*path=*/statement.ColumnString(3), creation, expiry,
            /*last_access=*/FirefoxMicroseconds(statement.ColumnInt64(5)),
            /*last_update=*/creation, secure,
            /*httponly=*/statement.ColumnBool(8),
            FirefoxSameSite(statement.ColumnInt(9), secure),
            net::COOKIE_PRIORITY_DEFAULT, /*partition_key=*/std::nullopt,
            FirefoxSourceScheme(statement.ColumnInt(11)), url::PORT_UNSPECIFIED,
            net::CookieSourceType::kOther,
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
