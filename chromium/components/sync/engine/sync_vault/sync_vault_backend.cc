// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/sync/engine/sync_vault/sync_vault_backend.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "components/sync/engine/sync_vault/sync_vault_connection_manager.h"
#include "components/sync/engine/sync_vault/sync_vault_store.h"

namespace syncer {

SyncVaultBackend::SyncVaultBackend(
    std::unique_ptr<SyncVaultStore> vault_store,
    SyncVaultDiagnosticsCallback diagnostics_callback)
    : vault_store_(std::move(vault_store)),
      diagnostics_callback_(std::move(diagnostics_callback)) {
  CHECK(vault_store_);
}

SyncVaultBackend::~SyncVaultBackend() = default;

std::unique_ptr<ServerConnectionManager>
SyncVaultBackend::CreateConnectionManager(
    CancelationSignal* cancelation_signal) {
  CHECK(vault_store_);
  CHECK(cancelation_signal);
  vault_store_->SetCancelationSignal(cancelation_signal);
  return std::make_unique<SyncVaultConnectionManager>(
      std::move(vault_store_), std::move(diagnostics_callback_));
}

}  // namespace syncer
