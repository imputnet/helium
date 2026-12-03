// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_COMMON_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_MANIFEST_HANDLER_H_
#define CHROME_COMMON_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_MANIFEST_HANDLER_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "extensions/common/extension.h"
#include "extensions/common/manifest_handler.h"

namespace extensions {

// Returns bounded provider-supplied UI text sanitized using Chromium's normal
// handling for user-controlled display strings, or nullopt for invalid input.
std::optional<std::string> SanitizeSyncVaultProviderDisplayText(
    std::string_view text,
    size_t maximum_bytes);

// Parsed, immutable declaration for an extension implementing opaque sync
// storage. The browser treats all user-facing strings as provider-supplied.
class SyncVaultProviderInfo : public Extension::ManifestData {
 public:
  struct AccountKey {
    // Provider-supplied explanation shown when requesting vault-key access.
    std::string reason;
  };

  explicit SyncVaultProviderInfo(std::optional<AccountKey> account_key);
  ~SyncVaultProviderInfo() override;

  SyncVaultProviderInfo(const SyncVaultProviderInfo&) = delete;
  SyncVaultProviderInfo& operator=(const SyncVaultProviderInfo&) = delete;

  static const SyncVaultProviderInfo* Get(const Extension* extension);

  const std::optional<AccountKey>& account_key() const { return account_key_; }

 private:
  std::optional<AccountKey> account_key_;
};

class SyncVaultProviderManifestHandler : public ManifestHandler {
 public:
  SyncVaultProviderManifestHandler();
  ~SyncVaultProviderManifestHandler() override;

  SyncVaultProviderManifestHandler(const SyncVaultProviderManifestHandler&) =
      delete;
  SyncVaultProviderManifestHandler& operator=(
      const SyncVaultProviderManifestHandler&) = delete;

  bool Parse(Extension* extension, std::u16string* error) override;
  bool AlwaysParseForType(Manifest::Type type) const override;

 private:
  base::span<const char* const> Keys() const override;
};

}  // namespace extensions

#endif  // CHROME_COMMON_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_MANIFEST_HANDLER_H_
