// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_UTILITY_IMPORTER_CHROMIUM_COOKIE_IMPORTER_H_
#define CHROME_UTILITY_IMPORTER_CHROMIUM_COOKIE_IMPORTER_H_

class Importer;
class ImporterBridge;

namespace user_data_importer {
struct SourceProfile;
}  // namespace user_data_importer

// Imports the cookies of the sites in the history of |source|, a
// Chromium-based browser, decrypting them with |source.encryption_keys|.
void ImportChromiumCookies(const user_data_importer::SourceProfile& source,
                           ImporterBridge& bridge,
                           const Importer& importer);

#endif  // CHROME_UTILITY_IMPORTER_CHROMIUM_COOKIE_IMPORTER_H_
