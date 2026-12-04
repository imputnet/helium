// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/sync/service/sync_client.h"

#include "components/os_crypt/async/common/encryptor.h"
#include "components/sync/engine/custom_sync_backend.h"

namespace syncer {

bool SyncClient::IsCustomSyncBackendConfigured() const {
  return false;
}

CustomSyncBackendStatus SyncClient::GetCustomSyncBackendStatus() const {
  return CustomSyncBackendStatus::kFeatureDisabled;
}

std::string SyncClient::GetCustomSyncBackendNamespace() const {
  return std::string();
}

std::unique_ptr<CustomSyncBackend> SyncClient::CreateCustomSyncBackend(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  return nullptr;
}

}  // namespace syncer
