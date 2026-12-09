// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_
#define CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_

#include <optional>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/values.h"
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
base::OnceClosure FetchSourceEncryptionKeys(
    const user_data_importer::SourceProfile& source,
    SourceEncryptionKeysCallback callback);

std::optional<base::DictValue> ReadLocalState(
    const user_data_importer::SourceProfile& source);

// Whether |source| is a Chromium-based browser.
bool IsChromiumBasedSource(const user_data_importer::SourceProfile& source);

bool SupportsSourceCookieSettings(
    const user_data_importer::SourceProfile& source);

enum class CookieDatabaseStatus { kReady, kLocked, kUnsupported };

CookieDatabaseStatus CheckSourceCookieDatabase(
    const user_data_importer::SourceProfile& source);

}  // namespace importer

#endif  // CHROME_BROWSER_IMPORTER_SOURCE_ENCRYPTION_KEYS_H_
