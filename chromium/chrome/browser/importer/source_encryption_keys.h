// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_
#define CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_

#include <vector>

#include "base/functional/callback_forward.h"
#include "components/user_data_importer/common/importer_data_types.h"

namespace importer {

using SourceEncryptionKeysCallback = base::OnceCallback<void(
    std::vector<user_data_importer::SourceEncryptionKey>)>;

// Whether Helium knows where |source|, a Chromium-based browser, keeps the key
// it encrypts its cookies with.
bool CanFetchSourceEncryptionKeys(
    const user_data_importer::SourceProfile& source);

// Reads the keys |source| encrypts its cookies with, and passes them to
// |callback|, or no keys if reading them fails or the user declines. This may
// ask the user for permission first, through a keychain or keyring prompt.
void FetchSourceEncryptionKeys(const user_data_importer::SourceProfile& source,
                               SourceEncryptionKeysCallback callback);

// Whether |source| encrypts its cookies with a key that Helium can't read,
// such as the app-bound key of Chrome on Windows. This blocks.
bool UsesAppBoundEncryption(const user_data_importer::SourceProfile& source);

// Whether |source| is a Chromium-based browser.
bool IsChromiumBasedSource(const user_data_importer::SourceProfile& source);

// Whether |source| is running with its cookie database locked, as
// Chromium-based browsers keep it on Windows, so that its cookies can't be
// read until it's closed. This blocks.
bool IsSourceCookieDatabaseLocked(
    const user_data_importer::SourceProfile& source);

}  // namespace importer

#endif  // CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_
