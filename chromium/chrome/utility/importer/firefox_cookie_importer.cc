// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/utility/importer/firefox_cookie_importer.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "chrome/common/importer/firefox_importer_utils.h"
#include "chrome/common/importer/importer_bridge.h"
#include "chrome/utility/importer/cookie_import_util.h"
#include "chrome/utility/importer/importer.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_constants.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/third_party/mozilla/url_parse.h"
#include "url/url_constants.h"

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

// Firefox records every scheme that set or read a cookie in its schemeMap.
constexpr int kSchemeHttp = 1 << 0;
constexpr int kSchemeHttps = 1 << 1;

net::CookieSourceScheme FirefoxSourceScheme(int scheme_map) {
  switch (scheme_map & (kSchemeHttp | kSchemeHttps)) {
    case kSchemeHttp:
      return net::CookieSourceScheme::kNonSecure;
    case kSchemeHttps:
      return net::CookieSourceScheme::kSecure;
    default:
      return net::CookieSourceScheme::kUnset;
  }
}

base::Time FirefoxMicroseconds(int64_t value) {
  return base::Time::UnixEpoch() + base::Microseconds(value);
}

// nsICookieService::BEHAVIOR_REJECT, as prefs.js stores it.
constexpr std::string_view kRejectAllCookies = "2";

// nsIPermissionManager::DENY_ACTION.
constexpr int kDenyAction = 2;

// The cookie settings of a profile: its permissions by origin, and whether it
// blocks the cookies of the sites that have none.
struct SourceCookieSettings {
  base::flat_map<std::string, int> permissions;
  bool block_by_default = false;
};

SourceCookieSettings ReadCookieSettings(const Importer& importer,
                                        const base::FilePath& profile_dir) {
  SourceCookieSettings settings;
  std::string prefs;
  if (base::ReadFileToString(profile_dir.AppendASCII("prefs.js"), &prefs)) {
    settings.block_by_default =
        GetPrefsJsValue(prefs, "network.cookie.cookieBehavior") ==
        kRejectAllCookies;
  }

  const base::FilePath path = profile_dir.AppendASCII("permissions.sqlite");
  if (!base::PathExists(path)) {
    return settings;
  }

  importer::ScopedDatabaseCopy copy(importer, path,
                                    sql::Database::Tag("FirefoxImporter"));
  sql::Database db(sql::Database::Tag("FirefoxImporter"));
  if (copy.path().empty() || !db.Open(copy.path()) ||
      !db.DoesTableExist("moz_perms")) {
    return settings;
  }

  // Permissions for containers and private windows carry origin attributes
  // after a "^", like the cookies that aren't imported.
  sql::Statement statement(db.GetUniqueStatement(
      "SELECT origin, permission FROM moz_perms WHERE type = 'cookie' "
      "AND permission != 0 AND INSTR(origin, '^') = 0 "
      "AND (expireType != 2 OR expireTime > ?)"));
  statement.BindInt64(0, base::Time::Now().InMillisecondsSinceUnixEpoch());
  std::vector<std::pair<std::string, int>> permissions;
  while (statement.Step()) {
    permissions.emplace_back(statement.ColumnString(0), statement.ColumnInt(1));
  }
  settings.permissions =
      base::flat_map<std::string, int>(std::move(permissions));
  return settings;
}

// Returns whether a profile with |settings| blocks the cookies of |host| over
// |scheme|. Like Firefox, this uses the permission of the origin, or else of
// the nearest parent domain within its site that has one.
bool IsBlockedOver(const SourceCookieSettings& settings,
                   std::string_view scheme,
                   std::string_view host) {
  const std::string site = importer::GetSite(host);
  while (true) {
    const auto permission = settings.permissions.find(
        base::StrCat({scheme, url::kStandardSchemeSeparator, host}));
    if (permission != settings.permissions.end()) {
      return permission->second == kDenyAction;
    }
    const size_t dot = host.find('.');
    if (host == site || dot == std::string_view::npos) {
      return settings.block_by_default;
    }
    host.remove_prefix(dot + 1);
  }
}

// Returns whether a profile with |settings| blocks |cookie| on its own site
// over any scheme in |scheme_map|, or over any it could have used if Firefox
// recorded none.
bool IsBlocked(const SourceCookieSettings& settings,
               const net::CanonicalCookie& cookie,
               int scheme_map) {
  if (!(scheme_map & (kSchemeHttp | kSchemeHttps))) {
    scheme_map =
        cookie.SecureAttribute() ? kSchemeHttps : kSchemeHttp | kSchemeHttps;
  }
  const std::string host = cookie.DomainWithoutDot();
  return ((scheme_map & kSchemeHttp) &&
          IsBlockedOver(settings, url::kHttpScheme, host)) ||
         ((scheme_map & kSchemeHttps) &&
          IsBlockedOver(settings, url::kHttpsScheme, host));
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
      importer, profile_dir.AppendASCII("places.sqlite"),
      "SELECT DISTINCT h.url FROM moz_places h JOIN moz_historyvisits v "
      "ON h.id = v.place_id WHERE h.hidden = 0 AND v.visit_type IN "
      "(1, 2, 3, 5, 6)");
  if (importer.cancelled() || visited_sites.empty()) {
    return;
  }
  const SourceCookieSettings cookie_settings =
      ReadCookieSettings(importer, profile_dir);

  const base::FilePath path = profile_dir.AppendASCII("cookies.sqlite");
  if (!base::PathExists(path)) {
    return;
  }

  importer::ScopedDatabaseCopy copy(importer, path,
                                    sql::Database::Tag("Cookie"));
  if (copy.path().empty() || importer.cancelled()) {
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
  while (!importer.cancelled() && statement.Step()) {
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
    const int scheme_map = statement.ColumnInt(11);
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
            FirefoxSourceScheme(scheme_map), url::PORT_UNSPECIFIED,
            net::CookieSourceType::kOther,
            net::CanonicalCookieFromStorageCallSite::
                kSqlitePersistentCookieStore);
    if (cookie && !IsBlocked(cookie_settings, *cookie, scheme_map)) {
      cookies.push_back(std::move(*cookie));
    }
  }

  importer::AdjustCreationTimes(cookies);
  if (!cookies.empty() && !importer.cancelled()) {
    bridge.SetCookies(cookies);
  }
}
