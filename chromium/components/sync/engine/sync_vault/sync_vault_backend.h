// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_BACKEND_H_
#define COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_BACKEND_H_

#include <memory>

#include "components/sync/engine/custom_sync_backend.h"
#include "components/sync/engine/sync_vault/sync_vault_connection_manager.h"

namespace syncer {

class CancelationSignal;
class SyncVaultStore;

// Adapts the private vault journal to the generic custom backend boundary.
class SyncVaultBackend final : public CustomSyncBackend {
 public:
  explicit SyncVaultBackend(
      std::unique_ptr<SyncVaultStore> vault_store,
      SyncVaultDiagnosticsCallback diagnostics_callback = {});
  ~SyncVaultBackend() override;

  SyncVaultBackend(const SyncVaultBackend&) = delete;
  SyncVaultBackend& operator=(const SyncVaultBackend&) = delete;

  std::unique_ptr<ServerConnectionManager> CreateConnectionManager(
      CancelationSignal* cancelation_signal) override;

 private:
  std::unique_ptr<SyncVaultStore> vault_store_;
  SyncVaultDiagnosticsCallback diagnostics_callback_;
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_BACKEND_H_
