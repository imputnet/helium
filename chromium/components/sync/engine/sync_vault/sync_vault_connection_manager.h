// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_CONNECTION_MANAGER_H_
#define COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_CONNECTION_MANAGER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "components/sync/engine/net/server_connection_manager.h"
#include "components/sync/engine/sync_vault/sync_vault_store.h"

namespace syncer {

struct SyncVaultStateDiagnostics {
  uint64_t entity_count = 0;
  uint64_t payload_bytes = 0;

  bool operator==(const SyncVaultStateDiagnostics&) const = default;
};

using SyncVaultDiagnosticsCallback =
    base::RepeatingCallback<void(std::optional<SyncVaultStoreError>,
                                 const sync_pb::SyncVaultCheckpoint&,
                                 std::optional<SyncVaultStateDiagnostics>)>;

// Serves Sync requests from a LoopbackServer whose state lives in a vault.
// Each request runs against the vault's current head, and its changes are
// published before the response is returned.
class SyncVaultConnectionManager : public ServerConnectionManager {
 public:
  SyncVaultConnectionManager(std::unique_ptr<SyncVaultStore> vault_store,
                             SyncVaultDiagnosticsCallback diagnostics_callback);
  SyncVaultConnectionManager(const SyncVaultConnectionManager&) = delete;
  SyncVaultConnectionManager& operator=(const SyncVaultConnectionManager&) =
      delete;
  ~SyncVaultConnectionManager() override;

 private:
  // ServerConnectionManager:
  HttpResponse PostBuffer(
      const std::string& buffer_in,
      std::string* buffer_out,
      const signin::AccessTokenInfo& access_token_info) override;

  HttpResponse ResponseForVaultError(SyncVaultStoreError error);

  std::unique_ptr<SyncVaultStore> vault_store_;
  SyncVaultDiagnosticsCallback diagnostics_callback_;
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_CONNECTION_MANAGER_H_
