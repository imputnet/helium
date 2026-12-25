// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_COORDINATOR_H_
#define CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_COORDINATOR_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/sync/private_sync/private_sync.mojom.h"
#include "chrome/browser/sync/private_sync/private_sync_prefs.h"
#include "chrome/browser/sync/private_sync/private_sync_provider_host.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/sync/engine/sync_vault/sync_vault_connection_manager.h"
#include "components/sync/service/sync_service_observer.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote_set.h"

class PrefService;
class Profile;
class ProfileKeyedServiceFactory;

namespace os_crypt_async {
class Encryptor;
class OSCryptAsync;
}  // namespace os_crypt_async

namespace syncer {
class CustomSyncBackend;
enum class CustomSyncBackendStatus;
}  // namespace syncer

namespace browser_sync {

// Runs private sync for a profile: sets up a vault with a provider, creates
// the Sync engine's backend for it, and reports its status.
class PrivateSyncCoordinator : public KeyedService,
                               public mojom::PrivateSyncHandler,
                               public PrivateSyncProviderHost::Observer,
                               public syncer::SyncServiceObserver {
 public:
  // Returns null when private sync is disabled, or no providers can be hosted
  // on this platform.
  static PrivateSyncCoordinator* Get(Profile* profile);
  static ProfileKeyedServiceFactory* GetFactory();

  // The engine keeps part of its state, encrypted, in `state_directory`.
  PrivateSyncCoordinator(PrefService& prefs,
                         base::FilePath state_directory,
                         PrivateSyncProviderHost& providers,
                         os_crypt_async::OSCryptAsync& os_crypt);
  PrivateSyncCoordinator(const PrivateSyncCoordinator&) = delete;
  PrivateSyncCoordinator& operator=(const PrivateSyncCoordinator&) = delete;
  ~PrivateSyncCoordinator() override;

  // Called once the profile's SyncService, which depends on this, exists.
  void AttachSyncService(syncer::SyncService* sync_service);

  // For syncer::SyncClient, once private sync is configured.
  syncer::CustomSyncBackendStatus GetBackendStatus() const;
  std::string GetBackendNamespace() const;
  std::unique_ptr<syncer::CustomSyncBackend> CreateBackend(
      scoped_refptr<os_crypt_async::Encryptor> encryptor);

  // A section for chrome://sync-internals.
  base::DictValue GetDebugInfo() const;

  void Bind(mojo::PendingReceiver<mojom::PrivateSyncHandler> receiver);

  // mojom::PrivateSyncHandler:
  void SetPage(mojo::PendingRemote<mojom::PrivateSyncPage> page) override;
  void SelectProvider(const std::string& provider_id) override;
  void CreateVault(const std::string& name) override;
  void ConnectVault(const std::string& vault_uuid) override;
  void UseProviderKey(bool use) override;
  void ConfirmRecoveryKeySaved() override;
  void EnterRecoveryKey(const std::string& recovery_key) override;
  void CancelSetup() override;
  void Retry() override;
  void Disconnect() override;

  // KeyedService:
  void Shutdown() override;

 private:
  using ProviderResponse = PrivateSyncProviderHost::Response;
  struct Setup;

  // PrivateSyncProviderHost::Observer:
  void OnProvidersChanged() override;
  void OnProviderWaitingForUser(const std::string& provider_id) override;
  void OnVaultChanged(const std::string& provider_id,
                      const std::string& vault_uuid) override;

  // syncer::SyncServiceObserver:
  void OnStateChanged(syncer::SyncService* sync_service) override;
  void OnSyncShutdown(syncer::SyncService* sync_service) override;

  // Setup steps.
  void OnSetupEncryptorReady(
      scoped_refptr<os_crypt_async::Encryptor> encryptor);
  void OnProviderConfigured(ProviderResponse response);
  void OnVaultsListed(ProviderResponse response);
  // Creates the chosen vault at the provider, then protects or verifies it.
  void CreateProviderVault();
  void OnVaultCreated(ProviderResponse response);
  void OnKeyEnvelopeRead(ProviderResponse response);
  void OnKeyWrapped(ProviderResponse response);
  void WriteKeyEnvelope();
  void OnKeyEnvelopeWritten(ProviderResponse response);
  void OnWrittenKeyEnvelopeRead(ProviderResponse response);
  void OnKeyUnwrapped(ProviderResponse response);
  void VerifyVault();
  void OnVaultVerified(base::expected<sync_pb::SyncVaultCheckpoint,
                                      syncer::SyncVaultStoreError> result);
  void SetError(mojom::PrivateSyncError error,
                std::optional<std::string> provider_message = std::nullopt);
  // Fails the current setup step, and abandons setup unless the step can be
  // retried.
  void OnSetupFailed(mojom::PrivateSyncError error,
                     std::optional<std::string> provider_message = {});
  void OnProviderFailed(const PrivateSyncProviderHost::Failure& failure);
  void ResetSetup(mojom::PrivateSyncError error);
  base::OnceCallback<void(ProviderResponse)> Continue(
      void (PrivateSyncCoordinator::*step)(ProviderResponse));

  // Running sync.
  void OnCheckpointAdvanced(
      const private_sync_prefs::Configuration& configuration,
      std::vector<uint8_t> encrypted_checkpoint);
  void OnVaultDiagnostics(
      const private_sync_prefs::Configuration& configuration,
      std::optional<syncer::SyncVaultStoreError> error,
      const sync_pb::SyncVaultCheckpoint& checkpoint,
      std::optional<syncer::SyncVaultStateDiagnostics> state);
  // Restarts the engine when whether it can run has changed.
  void UpdateBackend();
  void TriggerRefresh();

  std::optional<PrivateSyncProviderHost::Provider> FindProvider(
      const std::string& provider_id) const;
  bool UsesAccountKeys(const std::string& provider_id) const;
  mojom::PrivateSyncStatusPtr BuildStatus() const;
  void NotifyStatusChanged();

  const raw_ref<PrefService> prefs_;
  const base::FilePath state_directory_;
  const raw_ref<PrivateSyncProviderHost> providers_;
  const raw_ref<os_crypt_async::OSCryptAsync> os_crypt_;

  std::unique_ptr<Setup> setup_;
  bool busy_ = false;
  mojom::PrivateSyncError error_ = mojom::PrivateSyncError::kNone;
  std::optional<std::string> provider_message_;

  // The backend status that the engine last started with.
  std::optional<syncer::CustomSyncBackendStatus> backend_status_;
  // The engine's last result, for diagnostics.
  std::optional<syncer::SyncVaultStoreError> last_error_;
  sync_pb::SyncVaultCheckpoint last_checkpoint_;
  std::optional<syncer::SyncVaultStateDiagnostics> last_state_;
  base::Time last_success_;

  mojo::ReceiverSet<mojom::PrivateSyncHandler> receivers_;
  mojo::RemoteSet<mojom::PrivateSyncPage> pages_;
  base::ScopedObservation<PrivateSyncProviderHost,
                          PrivateSyncProviderHost::Observer>
      providers_observation_{this};
  base::ScopedObservation<syncer::SyncService, syncer::SyncServiceObserver>
      sync_service_observation_{this};
  base::WeakPtrFactory<PrivateSyncCoordinator> weak_ptr_factory_{this};
  // Invalidated when setup ends, which drops its pending steps.
  base::WeakPtrFactory<PrivateSyncCoordinator> setup_weak_ptr_factory_{this};
};

}  // namespace browser_sync

#endif  // CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_COORDINATOR_H_
