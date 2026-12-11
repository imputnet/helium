// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_UTILITY_IMPORTER_FIREFOX_COOKIE_IMPORTER_H_
#define CHROME_UTILITY_IMPORTER_FIREFOX_COOKIE_IMPORTER_H_

class Importer;
class ImporterBridge;

namespace base {
class FilePath;
}  // namespace base

// Imports the cookies of the sites in the history of the Firefox profile at
// |profile_dir|.
void ImportFirefoxCookies(const base::FilePath& profile_dir,
                          ImporterBridge& bridge,
                          const Importer& importer);

#endif  // CHROME_UTILITY_IMPORTER_FIREFOX_COOKIE_IMPORTER_H_
