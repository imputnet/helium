// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_UTILITY_IMPORTER_COOKIE_IMPORT_UTIL_H_
#define CHROME_UTILITY_IMPORTER_COOKIE_IMPORT_UTIL_H_

#include <stdint.h>

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/cstring_view.h"
#include "base/time/time.h"
#include "net/cookies/canonical_cookie.h"
#include "sql/database.h"
#include "url/gurl.h"

class Importer;

// Cookies are only imported for the sites in the source's history, so that the
// user stays signed in to the sites they use without bringing over every
// tracker that ever set a cookie.

namespace importer {

// Returns the registrable domain ("example.co.uk") of |host|, which may start
// with a dot like the domain of a cookie that applies to subdomains.
std::string GetSite(std::string_view host);

// Returns the URL that |cookie| was set from, as far as it records it.
GURL GetCookieSource(const net::CanonicalCookie& cookie);

// Copies the SQLite database at |path| to a temporary directory, along with
// its write-ahead log or rollback journal, so that the copy holds every
// committed change, even when its browser didn't shut down cleanly. A running
// Chromium keeps its history database locked, so it can only be copied, not
// read in place. Reading its cookie database in place could fail the
// browser's next commit and lose those changes, as Chromium doesn't wait out
// readers. A copy taken while the browser writes is retried.
class ScopedDatabaseCopy {
 public:
  // |tag| names the database in metrics, as for sql::Database.
  ScopedDatabaseCopy(const Importer& importer,
                     const base::FilePath& path,
                     sql::Database::Tag tag);
  ScopedDatabaseCopy(const ScopedDatabaseCopy&) = delete;
  ScopedDatabaseCopy& operator=(const ScopedDatabaseCopy&) = delete;
  ~ScopedDatabaseCopy();

  // The copy, or an empty path if copying failed.
  const base::FilePath& path() const { return path_; }

 private:
  base::ScopedTempDir dir_;
  base::FilePath path_;
};

// The cookie store caps a cookie's expiry at 400 days after its creation, so
// this moves the creation of the |cookies| that have been refreshed for longer
// than that forward, rather than have them expire as soon as they're imported.
// It keeps the order of a site's cookies of the same name, which decides the
// value the site reads first, and never makes a cookie look as new as one that
// was just set, which would give it the grace period of such cookies for
// cross-site requests.
void AdjustCreationTimes(std::vector<net::CanonicalCookie>& cookies);

// Returns the sites of the pages that |query| lists from the history database
// at |path|, with |params| bound to its parameters.
base::flat_set<std::string> ReadVisitedSites(
    const Importer& importer,
    const base::FilePath& path,
    base::cstring_view query,
    std::initializer_list<int64_t> params = {});

}  // namespace importer

#endif  // CHROME_UTILITY_IMPORTER_COOKIE_IMPORT_UTIL_H_
