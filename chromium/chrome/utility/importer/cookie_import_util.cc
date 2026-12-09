// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/utility/importer/cookie_import_util.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/utility/importer/importer.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/cookies/cookie_constants.h"
#include "net/cookies/cookie_util.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"
#include "url/third_party/mozilla/url_parse.h"
#include "url/url_constants.h"

namespace importer {

namespace {

// The database at |path| and the journals SQLite may keep next to it.
std::array<base::FilePath, 3> GetDatabaseFiles(const base::FilePath& path) {
  return {path, base::FilePath(path.value() + FILE_PATH_LITERAL("-wal")),
          base::FilePath(path.value() + FILE_PATH_LITERAL("-journal"))};
}

// What changes when a browser writes to one of the files of its database.
struct FileStamp {
  int64_t size;
  base::Time last_modified;

  friend bool operator==(const FileStamp&, const FileStamp&) = default;
};

std::array<std::optional<FileStamp>, 3> GetFileStamps(
    const std::array<base::FilePath, 3>& files) {
  std::array<std::optional<FileStamp>, 3> stamps;
  for (size_t i = 0; i < files.size(); ++i) {
    base::File::Info info;
    if (base::GetFileInfo(files[i], &info)) {
      stamps[i] = FileStamp{info.size, info.last_modified};
    }
  }
  return stamps;
}

// Copies the database at |path| and its journals to |copy|, and returns
// whether none of them changed in the meantime. If so, the copy holds the
// files as they were at one moment, which SQLite opens like it would after a
// crash.
bool CopyDatabase(const base::FilePath& path, const base::FilePath& copy) {
  const std::array<base::FilePath, 3> sources = GetDatabaseFiles(path);
  const std::array<base::FilePath, 3> copies = GetDatabaseFiles(copy);
  const std::array<std::optional<FileStamp>, 3> stamps = GetFileStamps(sources);
  if (!stamps[0]) {
    return false;
  }
  for (size_t i = 0; i < sources.size(); ++i) {
    base::DeleteFile(copies[i]);
    if (stamps[i] && !base::CopyFile(sources[i], copies[i])) {
      return false;
    }
  }
  return GetFileStamps(sources) == stamps;
}

// Whether the copy at |path| is intact, in case a write slipped past the file
// stamps, such as one in the same clock tick on a coarse file system.
bool IsIntact(const base::FilePath& path, sql::Database::Tag tag) {
  sql::Database db(tag);
  if (!db.Open(path)) {
    return false;
  }
  sql::Statement check(db.GetUniqueStatement("PRAGMA quick_check"));
  return check.Step() && check.ColumnStringView(0) == "ok";
}

}  // namespace

ScopedDatabaseCopy::ScopedDatabaseCopy(const Importer& importer,
                                       const base::FilePath& path,
                                       sql::Database::Tag tag) {
  if (!dir_.CreateUniqueTempDir()) {
    return;
  }
  const base::FilePath copy = dir_.GetPath().Append(path.BaseName());
  constexpr int kAttempts = 3;
  for (int attempt = 0; attempt < kAttempts && !importer.cancelled();
       ++attempt) {
    if (CopyDatabase(path, copy) && !importer.cancelled() &&
        IsIntact(copy, tag)) {
      path_ = copy;
      return;
    }
  }
}

ScopedDatabaseCopy::~ScopedDatabaseCopy() = default;

void AdjustCreationTimes(std::vector<net::CanonicalCookie>& cookies) {
  // See CanonicalCookie::ValidateAndAdjustExpiryDate(). The cookie store moves
  // the expiry of a cookie that's kept out of the grace period up by as much.
  constexpr base::TimeDelta kMaxCookieLifetime = base::Days(400);
  const base::Time latest = base::Time::Now() - net::kLaxAllowUnsafeMaxAge;

  // A site's cookies of each name, oldest first, which is the order the
  // cookie store sends cookies with paths of the same length in.
  std::map<std::pair<std::string, std::string>, std::vector<size_t>> groups;
  for (size_t i = 0; i < cookies.size(); ++i) {
    groups[{cookies[i].Name(), GetSite(cookies[i].Domain())}].push_back(i);
  }
  for (auto& [key, indices] : groups) {
    std::ranges::stable_sort(
        indices, {}, [&](size_t i) { return cookies[i].CreationDate(); });
    base::Time previous;
    for (size_t i : indices) {
      const net::CanonicalCookie& cookie = cookies[i];
      base::Time creation = cookie.CreationDate();
      if (!cookie.ExpiryDate().is_null()) {
        creation = std::max(
            creation,
            std::min(cookie.ExpiryDate() - kMaxCookieLifetime, latest));
      }
      if (!previous.is_null() && creation <= previous) {
        creation = previous + base::Microseconds(1);
      }
      previous = creation;
      if (creation == cookie.CreationDate()) {
        continue;
      }
      std::unique_ptr<net::CanonicalCookie> adjusted =
          net::CanonicalCookie::FromStorage(
              cookie.Name(), cookie.Value(), cookie.Domain(), cookie.Path(),
              creation, cookie.ExpiryDate(), cookie.LastAccessDate(),
              std::max(cookie.LastUpdateDate(), creation),
              cookie.SecureAttribute(), cookie.IsHttpOnly(), cookie.SameSite(),
              cookie.Priority(), cookie.PartitionKey(), cookie.SourceScheme(),
              cookie.SourcePort(), cookie.SourceType(),
              net::CanonicalCookieFromStorageCallSite::
                  kSqlitePersistentCookieStore);
      if (adjusted) {
        cookies[i] = std::move(*adjusted);
      }
    }
  }
}

std::string GetSite(std::string_view host) {
  host = base::TrimString(host, ".", base::TRIM_LEADING);
  std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
      host, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? std::string(host) : site;
}

GURL GetCookieSource(const net::CanonicalCookie& cookie) {
  const bool secure = cookie.SecureAttribute() ||
                      cookie.SourceScheme() == net::CookieSourceScheme::kSecure;
  const GURL source = net::cookie_util::SimulatedCookieSource(
      cookie, secure ? url::kHttpsScheme : url::kHttpScheme);
  if (cookie.SourcePort() == url::PORT_UNSPECIFIED ||
      cookie.SourcePort() == url::PORT_INVALID) {
    return source;
  }
  const std::string port = base::NumberToString(cookie.SourcePort());
  GURL::Replacements replacements;
  replacements.SetPortStr(port);
  return source.ReplaceComponents(replacements);
}

base::flat_set<std::string> ReadVisitedSites(
    const Importer& importer,
    const base::FilePath& path,
    base::cstring_view query,
    std::initializer_list<int64_t> params) {
  if (!base::PathExists(path)) {
    return {};
  }

  ScopedDatabaseCopy copy(importer, path, sql::Database::Tag("History"));
  if (copy.path().empty() || importer.cancelled()) {
    return {};
  }

  sql::Database db(sql::Database::Tag("History"));
  if (!db.Open(copy.path())) {
    return {};
  }

  std::vector<std::string> sites;
  sql::Statement statement(db.GetUniqueStatement(query));
  int index = 0;
  for (int64_t param : params) {
    statement.BindInt64(index++, param);
  }
  while (!importer.cancelled() && statement.Step()) {
    GURL url(statement.ColumnStringView(0));
    if (url.SchemeIsHTTPOrHTTPS()) {
      sites.push_back(GetSite(url.host()));
    }
  }
  return base::flat_set<std::string>(std::move(sites));
}

}  // namespace importer
