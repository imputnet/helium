// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/common/extensions/api/sync_vault_provider/sync_vault_provider_manifest_handler.h"

#include <memory>
#include <utility>

#include "base/i18n/rtl.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/common/extensions/api/manifest_types.h"
#include "extensions/common/manifest_constants.h"
#include "extensions/common/manifest_handlers/permissions_parser.h"

namespace extensions {

namespace {

constexpr size_t kMaximumAccountKeyReasonBytes = 512;

}  // namespace

std::optional<std::string> SanitizeSyncVaultProviderDisplayText(
    std::string_view text,
    size_t maximum_bytes) {
  if (text.empty() || text.size() > maximum_bytes ||
      !base::IsStringUTF8(text)) {
    return std::nullopt;
  }
  std::u16string sanitized =
      base::CollapseWhitespace(base::UTF8ToUTF16(text), true);
  if (sanitized.empty()) {
    return std::nullopt;
  }
  base::i18n::SanitizeUserSuppliedString(&sanitized);
  return base::UTF16ToUTF8(sanitized);
}

SyncVaultProviderInfo::SyncVaultProviderInfo(
    std::optional<AccountKey> account_key)
    : account_key_(std::move(account_key)) {}

SyncVaultProviderInfo::~SyncVaultProviderInfo() = default;

// static
const SyncVaultProviderInfo* SyncVaultProviderInfo::Get(
    const Extension* extension) {
  return extension->GetManifestData<SyncVaultProviderInfo>(
      manifest_keys::kSyncVaultProvider);
}

SyncVaultProviderManifestHandler::SyncVaultProviderManifestHandler() = default;
SyncVaultProviderManifestHandler::~SyncVaultProviderManifestHandler() = default;

bool SyncVaultProviderManifestHandler::Parse(Extension* extension,
                                             std::u16string* error) {
  const bool has_permission = PermissionsParser::HasAPIPermission(
      extension, mojom::APIPermissionID::kSyncVaultProvider);
  const base::DictValue* declaration =
      extension->manifest()->FindDictPath(manifest_keys::kSyncVaultProvider);

  if (has_permission && !declaration) {
    *error = manifest_errors::kInvalidSyncVaultProviderMissingDeclaration;
    return false;
  }
  if (!has_permission && declaration) {
    extension->AddInstallWarning(InstallWarning(
        manifest_errors::kInvalidSyncVaultProviderMissingPermission));
    return true;
  }
  if (!has_permission) {
    return true;
  }

  auto parsed = api::manifest_types::SyncVaultProvider::FromValue(*declaration);
  if (!parsed.has_value()) {
    *error = std::move(parsed).error();
    return false;
  }
  if (parsed->api_version != 1) {
    *error = manifest_errors::kInvalidSyncVaultProviderVersion;
    return false;
  }

  std::optional<SyncVaultProviderInfo::AccountKey> account_key;
  if (parsed->account_key) {
    std::optional<std::string> sanitized_reason =
        SanitizeSyncVaultProviderDisplayText(parsed->account_key->reason,
                                             kMaximumAccountKeyReasonBytes);
    if (!sanitized_reason) {
      *error = manifest_errors::kInvalidSyncVaultProviderAccountKey;
      return false;
    }
    account_key.emplace(std::move(*sanitized_reason));
  }

  extension->SetManifestData(
      manifest_keys::kSyncVaultProvider,
      std::make_unique<SyncVaultProviderInfo>(std::move(account_key)));
  return true;
}

base::span<const char* const> SyncVaultProviderManifestHandler::Keys() const {
  static constexpr const char* kKeys[] = {manifest_keys::kSyncVaultProvider};
  return kKeys;
}

bool SyncVaultProviderManifestHandler::AlwaysParseForType(
    Manifest::Type type) const {
  return type == Manifest::Type::kExtension;
}

}  // namespace extensions
