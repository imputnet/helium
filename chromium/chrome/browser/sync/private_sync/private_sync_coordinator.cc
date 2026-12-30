// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/sync/private_sync/private_sync_coordinator.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/containers/extend.h"
#include "base/feature_list.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "chrome/browser/sync/private_sync/private_sync_prefs.h"
#include "chrome/browser/sync/private_sync/private_sync_transport.h"
#include "chrome/common/pref_names.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/pref_service.h"
#include "components/sync/base/pref_names.h"
#include "components/sync/engine/cancelation_signal.h"
#include "components/sync/engine/sync_vault/sync_vault_backend.h"
#include "components/sync/engine/sync_vault/sync_vault_cryptographer.h"
#include "components/sync/engine/sync_vault/sync_vault_format.h"
#include "components/sync/engine/sync_vault/sync_vault_limits.h"
#include "components/sync/engine/sync_vault/sync_vault_store.h"
#include "components/sync/service/sync_backend_type.h"
#include "components/sync/service/sync_client.h"
#include "components/sync/service/sync_service.h"
#include "crypto/hash.h"
#include "crypto/random.h"
#include "crypto/secure_util.h"
#include "extensions/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_EXTENSIONS)
#include "chrome/browser/extensions/api/sync_vault_provider/sync_vault_provider_service.h"
#include "extensions/common/extension_features.h"
#endif

namespace browser_sync {

namespace {

using mojom::PrivateSyncError;
using mojom::PrivateSyncSetupStep;
using Provider = PrivateSyncProviderHost::Provider;
using ProviderError = PrivateSyncProviderHost::Error;
using ProviderState = PrivateSyncProviderHost::State;
using syncer::SyncVaultStoreError;

// Where a provider that keeps the vault key stores its wrapped copy.
constexpr char kKeyEnvelopeObjectId[] = "helium-vault-key-envelope-v1";

// A recovery key is the vault key followed by the start of its SHA-256 hash,
// which catches typos, in Crockford's base32 and in groups of four. It has no
// symbols, and is read case-insensitively with look-alike letters as digits.
constexpr std::string_view kRecoveryKeyAlphabet =
    "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr size_t kRecoveryKeyChecksumBytes = 3;
constexpr size_t kRecoveryKeyBytes =
    syncer::SyncVaultCryptographer::kVaultKeySize + kRecoveryKeyChecksumBytes;
static_assert(kRecoveryKeyBytes * 8 % 5 == 0);

std::string EncodeRecoveryKey(base::span<const uint8_t> vault_key) {
  const std::array<uint8_t, crypto::hash::kSha256Size> digest =
      crypto::hash::Sha256(vault_key);
  // Reserved up front, as growing would leave copies of the key behind.
  std::vector<uint8_t> data;
  data.reserve(kRecoveryKeyBytes);
  base::Extend(data, vault_key);
  base::Extend(data, base::span(digest).first<kRecoveryKeyChecksumBytes>());

  std::string recovery_key;
  uint32_t bits = 0;
  int bit_count = 0;
  for (uint8_t byte : data) {
    bits = (bits << 8) | byte;
    bit_count += 8;
    while (bit_count >= 5) {
      bit_count -= 5;
      if (recovery_key.size() % 5 == 4) {
        recovery_key += '-';
      }

      recovery_key += kRecoveryKeyAlphabet[(bits >> bit_count) & 31];
    }
  }

  crypto::SecureZeroBuffer(data);
  return recovery_key;
}

// Returns the vault key in `recovery_key`, or nothing if it is mistyped.
std::optional<std::vector<uint8_t>> DecodeRecoveryKey(
    std::string_view recovery_key) {
  // Reserved up front for the same reason as above.
  std::vector<uint8_t> data;
  data.reserve(recovery_key.size() * 5 / 8);
  uint32_t bits = 0;
  int bit_count = 0;
  for (char c : recovery_key) {
    if (c == '-' || base::IsAsciiWhitespace(c)) {
      continue;
    }

    c = base::ToUpperASCII(c);
    if (c == 'O') {
      c = '0';
    } else if (c == 'I' || c == 'L') {
      c = '1';
    }

    const size_t value = kRecoveryKeyAlphabet.find(c);
    if (value == std::string_view::npos) {
      crypto::SecureZeroBuffer(data);
      return std::nullopt;
    }

    bits = (bits << 5) | static_cast<uint32_t>(value);
    bit_count += 5;
    if (bit_count >= 8) {
      bit_count -= 8;
      data.push_back(static_cast<uint8_t>(bits >> bit_count));
    }
  }

  std::optional<std::vector<uint8_t>> vault_key;
  if (data.size() == kRecoveryKeyBytes && bit_count == 0) {
    auto [key, checksum] = base::span(data).split_at(
        syncer::SyncVaultCryptographer::kVaultKeySize);
    const std::array<uint8_t, crypto::hash::kSha256Size> digest =
        crypto::hash::Sha256(key);
    if (std::ranges::equal(
            base::span(digest).first<kRecoveryKeyChecksumBytes>(), checksum)) {
      vault_key.emplace(key.begin(), key.end());
    }
  }

  crypto::SecureZeroBuffer(data);
  return vault_key;
}

PrivateSyncError ToPrivateSyncError(ProviderError error) {
  switch (error) {
    case ProviderError::kAuthRequired:
      return PrivateSyncError::kAuthenticationRequired;
    case ProviderError::kNetworkError:
    case ProviderError::kTemporaryError:
      return PrivateSyncError::kNetworkError;
    case ProviderError::kQuotaExceeded:
      return PrivateSyncError::kQuotaExceeded;
    case ProviderError::kAccessDenied:
      return PrivateSyncError::kAccessDenied;
    case ProviderError::kAborted:
      return PrivateSyncError::kProviderUnavailable;
    case ProviderError::kNotFound:
    case ProviderError::kConflict:
    case ProviderError::kInvalidData:
    case ProviderError::kUnsupported:
      return PrivateSyncError::kFailed;
  }
}

PrivateSyncError ToPrivateSyncError(SyncVaultStoreError error) {
  switch (error) {
    case SyncVaultStoreError::kAuthenticationRequired:
      return PrivateSyncError::kAuthenticationRequired;
    case SyncVaultStoreError::kConflict:
    case SyncVaultStoreError::kNetworkError:
    case SyncVaultStoreError::kTemporaryError:
    case SyncVaultStoreError::kIncompleteHistory:
      return PrivateSyncError::kNetworkError;
    case SyncVaultStoreError::kQuotaExceeded:
      return PrivateSyncError::kQuotaExceeded;
    case SyncVaultStoreError::kAccessDenied:
      return PrivateSyncError::kAccessDenied;
    case SyncVaultStoreError::kAborted:
      return PrivateSyncError::kProviderUnavailable;
    case SyncVaultStoreError::kAuthenticationFailed:
      return PrivateSyncError::kWrongRecoveryKey;
    case SyncVaultStoreError::kUnsupportedVersion:
      return PrivateSyncError::kUnsupportedVersion;
    case SyncVaultStoreError::kInvalidData:
    case SyncVaultStoreError::kRollback:
    case SyncVaultStoreError::kFork:
    case SyncVaultStoreError::kCheckpointPersistenceFailed:
      return PrivateSyncError::kIntegrityError;
    case SyncVaultStoreError::kUnsupported:
      return PrivateSyncError::kFailed;
  }
}

// Errors after which syncing would not help until the user intervenes.
private_sync_prefs::BlockedReason GetBlockedReason(SyncVaultStoreError error) {
  switch (ToPrivateSyncError(error)) {
    case PrivateSyncError::kUnsupportedVersion:
      return private_sync_prefs::BlockedReason::kUnsupportedVersion;
    case PrivateSyncError::kWrongRecoveryKey:
    case PrivateSyncError::kIntegrityError:
      return private_sync_prefs::BlockedReason::kIntegrityError;
    default:
      return private_sync_prefs::BlockedReason::kNone;
  }
}

std::string ToString(std::optional<SyncVaultStoreError> error) {
  return error ? base::NumberToString(static_cast<int>(*error)) : "None";
}

std::string ToString(std::optional<ProviderState> state) {
  if (!state) {
    return "Unknown";
  }

  switch (*state) {
    case ProviderState::kReady:
      return "Ready";
    case ProviderState::kAuthRequired:
      return "Authentication required";
    case ProviderState::kOffline:
      return "Offline";
    case ProviderState::kQuotaExceeded:
      return "Quota exceeded";
  }
}

// Returns an empty checkpoint for the vault once its head has been
// authenticated.
base::expected<sync_pb::SyncVaultCheckpoint, SyncVaultStoreError>
VerifyVaultOnBackgroundSequence(
    std::unique_ptr<syncer::SyncVaultTransport> transport,
    std::string vault_uuid,
    std::vector<uint8_t> vault_key,
    bool initialize,
    scoped_refptr<base::RefCountedData<syncer::CancelationSignal>>
        cancelation) {
  auto store = syncer::SyncVaultStore::Create(
      std::move(transport), vault_key, std::move(vault_uuid), std::nullopt,
      base::BindRepeating(
          [](const sync_pb::SyncVaultCheckpoint&) { return true; }));
  crypto::SecureZeroBuffer(vault_key);
  if (!store.has_value()) {
    return base::unexpected(store.error());
  }

  (*store)->SetCancelationSignal(&cancelation->data);

  if (initialize) {
    auto initialized = (*store)->Initialize();
    if (!initialized.has_value()) {
      return base::unexpected(initialized.error());
    }
  }

  auto verified = (*store)->Verify();
  if (!verified.has_value()) {
    return base::unexpected(verified.error());
  }

  return (*store)->checkpoint();
}

// Runs on the Sync engine's sequence.
bool PersistCheckpoint(
    scoped_refptr<base::SequencedTaskRunner> ui_task_runner,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    base::RepeatingCallback<void(std::vector<uint8_t>)> on_checkpoint,
    const sync_pb::SyncVaultCheckpoint& checkpoint) {
  std::optional<std::vector<uint8_t>> encrypted =
      encryptor->EncryptString(checkpoint.SerializeAsString());
  return encrypted &&
         ui_task_runner->PostTask(
             FROM_HERE, base::BindOnce(on_checkpoint, std::move(*encrypted)));
}

class CoordinatorFactory final : public ProfileKeyedServiceFactory {
 public:
  static CoordinatorFactory* GetInstance() {
    static base::NoDestructor<CoordinatorFactory> instance;
    return instance.get();
  }

  PrivateSyncCoordinator* Get(Profile* profile) {
    return static_cast<PrivateSyncCoordinator*>(
        GetServiceForBrowserContext(profile, /*create=*/true));
  }

 private:
  friend class base::NoDestructor<CoordinatorFactory>;

  CoordinatorFactory()
      : ProfileKeyedServiceFactory(
            "PrivateSyncCoordinator",
            ProfileSelections::BuildRedirectedInIncognito()) {
#if BUILDFLAG(ENABLE_EXTENSIONS)
    DependsOn(extensions::SyncVaultProviderServiceFactory::GetInstance());
#endif
  }

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override {
    PrivateSyncProviderHost* providers = nullptr;
#if BUILDFLAG(ENABLE_EXTENSIONS)
    if (base::FeatureList::IsEnabled(
            extensions_features::kApiSyncVaultProvider)) {
      providers =
          extensions::SyncVaultProviderServiceFactory::GetForBrowserContext(
              context);
    }
#endif
    if (!providers) {
      return nullptr;
    }

    Profile* profile = Profile::FromBrowserContext(context);
    return std::make_unique<PrivateSyncCoordinator>(
        *profile->GetPrefs(), profile->GetPath().AppendASCII("Private Sync"),
        *providers, *g_browser_process->os_crypt_async());
  }
};

}  // namespace

struct PrivateSyncCoordinator::Setup {
  explicit Setup(std::string provider_id)
      : provider_id(std::move(provider_id)) {}
  ~Setup() {
    crypto::SecureZeroBuffer(vault_key);
    crypto::SecureZeroBuffer(key_envelope);
  }

  const std::string provider_id;
  PrivateSyncSetupStep step = PrivateSyncSetupStep::kConfiguringProvider;
  std::vector<mojom::PrivateSyncVaultPtr> vaults;
  std::string vault_uuid;
  std::string vault_name;
  bool creating_vault = false;
  // The vault key was offered to the provider for wrapping.
  bool key_sent_to_provider = false;
  // The provider is configuring itself, and waits for the user.
  bool provider_waiting_for_user = false;
  // Encrypts the local copy of the vault key, checked before setup starts.
  scoped_refptr<os_crypt_async::Encryptor> encryptor;
  std::vector<uint8_t> vault_key;
  std::vector<uint8_t> key_envelope;
  // Ends verification that waits on the provider once setup ends, including
  // at shutdown, when the UI thread no longer serves its requests.
  const scoped_refptr<base::RefCountedData<syncer::CancelationSignal>>
      cancelation = base::MakeRefCounted<
          base::RefCountedData<syncer::CancelationSignal>>();
};

// static
PrivateSyncCoordinator* PrivateSyncCoordinator::Get(Profile* profile) {
  return CoordinatorFactory::GetInstance()->Get(profile);
}

// static
ProfileKeyedServiceFactory* PrivateSyncCoordinator::GetFactory() {
  return CoordinatorFactory::GetInstance();
}

PrivateSyncCoordinator::PrivateSyncCoordinator(
    PrefService& prefs,
    base::FilePath state_directory,
    PrivateSyncProviderHost& providers,
    os_crypt_async::OSCryptAsync& os_crypt)
    : prefs_(prefs),
      state_directory_(std::move(state_directory)),
      providers_(providers),
      os_crypt_(os_crypt) {
  providers_observation_.Observe(&providers);
}

PrivateSyncCoordinator::~PrivateSyncCoordinator() = default;

void PrivateSyncCoordinator::AttachSyncService(
    syncer::SyncService* sync_service) {
  sync_service_observation_.Observe(sync_service);
  if (private_sync_prefs::IsConfigured(*prefs_)) {
    backend_status_ = GetBackendStatus();
  }
}

syncer::CustomSyncBackendStatus PrivateSyncCoordinator::GetBackendStatus()
    const {
  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  if (!configuration || !FindProvider(configuration->provider_id)) {
    return syncer::CustomSyncBackendStatus::kProviderUnavailable;
  }

  if (private_sync_prefs::GetBlockedReason(*prefs_) !=
      private_sync_prefs::BlockedReason::kNone) {
    return syncer::CustomSyncBackendStatus::kReconciliationBlocked;
  }

  return syncer::CustomSyncBackendStatus::kEnabled;
}

std::string PrivateSyncCoordinator::GetBackendNamespace() const {
  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  return configuration ? "helium-private-sync:" + configuration->vault_uuid
                       : std::string();
}

std::unique_ptr<syncer::CustomSyncBackend>
PrivateSyncCoordinator::CreateBackend(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  backend_status_ = GetBackendStatus();
  if (*backend_status_ != syncer::CustomSyncBackendStatus::kEnabled) {
    return nullptr;
  }

  // Blocking changes the status, so that Retry() restarts the engine.
  auto block = [this] {
    private_sync_prefs::SetBlockedReason(
        *prefs_, private_sync_prefs::BlockedReason::kIntegrityError);
    backend_status_ = GetBackendStatus();
    NotifyStatusChanged();
    return nullptr;
  };

  private_sync_prefs::Configuration configuration =
      *private_sync_prefs::ReadConfiguration(*prefs_);
  std::optional<std::string> vault_key =
      encryptor ? encryptor->DecryptData(configuration.encrypted_vault_key)
                : std::nullopt;
  if (!vault_key) {
    // The OS key store can no longer open the local copy of the vault key.
    return block();
  }

  std::optional<std::vector<uint8_t>> encrypted_checkpoint =
      private_sync_prefs::ReadEncryptedCheckpoint(*prefs_);
  std::optional<std::string> serialized =
      encrypted_checkpoint ? encryptor->DecryptData(*encrypted_checkpoint)
                           : std::nullopt;
  std::optional<sync_pb::SyncVaultCheckpoint> checkpoint =
      serialized ? syncer::ParseSyncVaultCheckpoint(*serialized)
                 : std::nullopt;
  if (!checkpoint) {
    // Without the checkpoint, rollbacks cannot be detected.
    crypto::SecureZeroBuffer(base::as_writable_byte_span(*vault_key));
    return block();
  }

  const scoped_refptr<base::SequencedTaskRunner> ui_task_runner =
      base::SequencedTaskRunner::GetCurrentDefault();
  auto store = syncer::SyncVaultStore::Create(
      std::make_unique<PrivateSyncTransport>(
          &*providers_, configuration.provider_id, configuration.vault_uuid),
      base::as_byte_span(*vault_key), configuration.vault_uuid,
      std::move(checkpoint),
      base::BindRepeating(
          &PersistCheckpoint, ui_task_runner, encryptor,
          base::BindRepeating(&PrivateSyncCoordinator::OnCheckpointAdvanced,
                              weak_ptr_factory_.GetWeakPtr(), configuration)),
      state_directory_.AppendASCII("State"));
  crypto::SecureZeroBuffer(base::as_writable_byte_span(*vault_key));
  if (!store.has_value()) {
    return nullptr;
  }

  return std::make_unique<syncer::SyncVaultBackend>(
      std::move(*store),
      base::BindPostTask(
          ui_task_runner,
          base::BindRepeating(&PrivateSyncCoordinator::OnVaultDiagnostics,
                              weak_ptr_factory_.GetWeakPtr(), configuration)));
}

base::DictValue PrivateSyncCoordinator::GetDebugInfo() const {
  auto stat = [](std::string name, std::string value) {
    return base::DictValue()
        .Set("stat_name", std::move(name))
        .Set("stat_value", std::move(value))
        .Set("stat_status", "");
  };
  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  base::ListValue info;
  info.Append(
      stat("Vault", configuration ? configuration->vault_uuid : "None"));
  auto section = [&info] {
    return base::DictValue()
        .Set("title", "Private Sync")
        .Set("data", std::move(info))
        .Set("is_sensitive", true);
  };
  if (!configuration) {
    return section();
  }

  info.Append(stat("Provider", configuration->provider_id));
  info.Append(stat("Provider state", ToString(providers_->GetProviderState(
                                         configuration->provider_id))));
  info.Append(
      stat("Blocked", base::NumberToString(static_cast<int>(
                          private_sync_prefs::GetBlockedReason(*prefs_)))));
  info.Append(stat("Last error", ToString(last_error_)));
  info.Append(stat("Last success",
                   last_success_.is_null()
                       ? "Never"
                       : base::NumberToString(
                             last_success_.InMillisecondsSinceUnixEpoch())));
  info.Append(
      stat("Generation", base::NumberToString(last_checkpoint_.generation())));
  if (last_state_) {
    info.Append(
        stat("Entities", base::NumberToString(last_state_->entity_count)));
    info.Append(stat("Payload bytes",
                     base::NumberToString(last_state_->payload_bytes)));
  }

  return section();
}

void PrivateSyncCoordinator::Bind(
    mojo::PendingReceiver<mojom::PrivateSyncHandler> receiver) {
  receivers_.Add(this, std::move(receiver));
}

void PrivateSyncCoordinator::SetPage(
    mojo::PendingRemote<mojom::PrivateSyncPage> page) {
  pages_.Get(pages_.Add(std::move(page)))->StatusChanged(BuildStatus());
}

void PrivateSyncCoordinator::SelectProvider(const std::string& provider_id) {
  if (busy_ || private_sync_prefs::IsConfigured(*prefs_) ||
      prefs_->GetBoolean(syncer::prefs::kEnableLocalSyncBackend) ||
      !FindProvider(provider_id)) {
    return;
  }

  ResetSetup(PrivateSyncError::kNone);
  setup_ = std::make_unique<Setup>(provider_id);
  busy_ = true;
  os_crypt_->GetInstance(
      base::BindOnce(&PrivateSyncCoordinator::OnSetupEncryptorReady,
                     setup_weak_ptr_factory_.GetWeakPtr()));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnSetupEncryptorReady(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  // Setup couldn't save the vault key, so it stops before the provider does
  // anything.
  if (!encryptor || !encryptor->IsEncryptionAvailable()) {
    OnSetupFailed(PrivateSyncError::kFailed);
    return;
  }

  setup_->encryptor = std::move(encryptor);
  providers_->Configure(
      setup_->provider_id,
      Continue(&PrivateSyncCoordinator::OnProviderConfigured));
}

void PrivateSyncCoordinator::OnProviderConfigured(ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  setup_->provider_waiting_for_user = false;
  providers_->ListVaults(setup_->provider_id,
                         Continue(&PrivateSyncCoordinator::OnVaultsListed));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnVaultsListed(ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  for (const auto& vault : response->vaults) {
    setup_->vaults.push_back(
        mojom::PrivateSyncVault::New(vault.uuid, vault.name));
  }

  setup_->step = PrivateSyncSetupStep::kChoosingVault;
  busy_ = false;
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::CreateVault(const std::string& name) {
  // Normalized as providers' vault lists are, so that the provider accepts the
  // name once the key is chosen.
  const std::u16string collapsed = base::CollapseWhitespace(
      base::UTF8ToUTF16(name), /*trim_sequences_with_line_breaks=*/true);
  std::string vault_name;
  base::TruncateUTF8ToByteSize(base::UTF16ToUTF8(collapsed),
                               PrivateSyncProviderHost::kMaximumVaultNameBytes,
                               &vault_name);
  if (!setup_ || busy_ ||
      setup_->step != PrivateSyncSetupStep::kChoosingVault ||
      vault_name.empty()) {
    return;
  }

  // The provider creates the vault only once the user chooses how to protect
  // its key, so that canceling before then leaves nothing behind.
  setup_->vault_uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  setup_->vault_name = std::move(vault_name);
  setup_->creating_vault = true;
  setup_->vault_key =
      crypto::RandBytesAsVector(syncer::SyncVaultCryptographer::kVaultKeySize);
  setup_->key_envelope.clear();
  setup_->step = UsesAccountKeys(setup_->provider_id)
                     ? PrivateSyncSetupStep::kProtectingKey
                     : PrivateSyncSetupStep::kSavingRecoveryKey;
  SetError(PrivateSyncError::kNone);
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::CreateProviderVault() {
  busy_ = true;
  SetError(PrivateSyncError::kNone);
  // Retries reuse the UUID, so the provider creates the vault only once.
  providers_->CreateVault(setup_->provider_id, setup_->vault_uuid,
                          setup_->vault_name,
                          Continue(&PrivateSyncCoordinator::OnVaultCreated));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnVaultCreated(ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  if (setup_->step != PrivateSyncSetupStep::kProtectingKey) {
    VerifyVault();
  } else if (!setup_->key_envelope.empty()) {
    // An earlier attempt may have stored this envelope, which wrapping again
    // might not reproduce.
    WriteKeyEnvelope();
  } else {
    setup_->key_sent_to_provider = true;
    providers_->WrapKey(setup_->provider_id, setup_->vault_uuid,
                        setup_->vault_key,
                        Continue(&PrivateSyncCoordinator::OnKeyWrapped));
  }
}

void PrivateSyncCoordinator::ConnectVault(const std::string& vault_uuid) {
  if (!setup_ || busy_ ||
      setup_->step != PrivateSyncSetupStep::kChoosingVault ||
      std::ranges::none_of(setup_->vaults, [&](const auto& vault) {
        return vault->uuid == vault_uuid;
      })) {
    return;
  }

  setup_->vault_uuid = vault_uuid;
  setup_->vault_name = (*std::ranges::find(setup_->vaults, vault_uuid,
                                           &mojom::PrivateSyncVault::uuid))
                           ->name;
  setup_->creating_vault = false;
  SetError(PrivateSyncError::kNone);
  if (!UsesAccountKeys(setup_->provider_id)) {
    setup_->step = PrivateSyncSetupStep::kEnteringRecoveryKey;
    NotifyStatusChanged();
    return;
  }

  busy_ = true;
  providers_->ReadObject(setup_->provider_id, vault_uuid, kKeyEnvelopeObjectId,
                         syncer::kSyncVaultMaximumMetadataPlaintextBytes,
                         Continue(&PrivateSyncCoordinator::OnKeyEnvelopeRead));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnKeyEnvelopeRead(ProviderResponse response) {
  if (!response.has_value() &&
      response.error().error != ProviderError::kNotFound) {
    OnProviderFailed(response.error());
    return;
  }

  // A vault created with a recovery key has no envelope.
  if (response.has_value()) {
    setup_->key_envelope = std::move(response->data);
    setup_->step = PrivateSyncSetupStep::kRecoveringKey;
  } else {
    setup_->step = PrivateSyncSetupStep::kEnteringRecoveryKey;
  }

  busy_ = false;
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::UseProviderKey(bool use) {
  if (!setup_ || busy_ ||
      (setup_->step != PrivateSyncSetupStep::kProtectingKey &&
       setup_->step != PrivateSyncSetupStep::kRecoveringKey)) {
    return;
  }

  SetError(PrivateSyncError::kNone);
  const bool creating = setup_->step == PrivateSyncSetupStep::kProtectingKey;
  if (!use) {
    if (creating && setup_->key_sent_to_provider) {
      // The provider has seen this key and may hold an envelope for it, so
      // keeping a vault from it needs a new key and a new vault.
      setup_->vault_uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
      crypto::SecureZeroBuffer(setup_->vault_key);
      setup_->vault_key = crypto::RandBytesAsVector(
          syncer::SyncVaultCryptographer::kVaultKeySize);
      setup_->key_envelope.clear();
      setup_->key_sent_to_provider = false;
    }

    setup_->step = creating ? PrivateSyncSetupStep::kSavingRecoveryKey
                            : PrivateSyncSetupStep::kEnteringRecoveryKey;
    NotifyStatusChanged();
    return;
  }

  if (creating) {
    CreateProviderVault();
    return;
  }

  busy_ = true;
  providers_->UnwrapKey(setup_->provider_id, setup_->vault_uuid,
                        setup_->key_envelope,
                        Continue(&PrivateSyncCoordinator::OnKeyUnwrapped));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnKeyWrapped(ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  setup_->key_envelope = std::move(response->key_envelope);
  WriteKeyEnvelope();
}

void PrivateSyncCoordinator::WriteKeyEnvelope() {
  providers_->WriteObject(
      setup_->provider_id, setup_->vault_uuid, kKeyEnvelopeObjectId,
      setup_->key_envelope, std::nullopt, std::nullopt,
      Continue(&PrivateSyncCoordinator::OnKeyEnvelopeWritten));
}

void PrivateSyncCoordinator::OnKeyEnvelopeWritten(ProviderResponse response) {
  if (response.has_value()) {
    VerifyVault();
    return;
  }

  // An earlier attempt may have written it already.
  const ProviderError error = response.error().error;
  if (error != ProviderError::kConflict &&
      error != ProviderError::kNetworkError &&
      error != ProviderError::kTemporaryError) {
    OnProviderFailed(response.error());
    return;
  }

  providers_->ReadObject(
      setup_->provider_id, setup_->vault_uuid, kKeyEnvelopeObjectId,
      syncer::kSyncVaultMaximumMetadataPlaintextBytes,
      Continue(&PrivateSyncCoordinator::OnWrittenKeyEnvelopeRead));
}

void PrivateSyncCoordinator::OnWrittenKeyEnvelopeRead(
    ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  if (response->data != setup_->key_envelope) {
    OnSetupFailed(PrivateSyncError::kFailed);
    return;
  }

  VerifyVault();
}

void PrivateSyncCoordinator::OnKeyUnwrapped(ProviderResponse response) {
  if (!response.has_value()) {
    OnProviderFailed(response.error());
    return;
  }

  setup_->vault_key = std::move(response->vault_key);
  VerifyVault();
}

void PrivateSyncCoordinator::ConfirmRecoveryKeySaved() {
  if (setup_ && !busy_ &&
      setup_->step == PrivateSyncSetupStep::kSavingRecoveryKey) {
    CreateProviderVault();
  }
}

void PrivateSyncCoordinator::EnterRecoveryKey(const std::string& recovery_key) {
  if (!setup_ || busy_ ||
      setup_->step != PrivateSyncSetupStep::kEnteringRecoveryKey) {
    return;
  }

  std::optional<std::vector<uint8_t>> key = DecodeRecoveryKey(recovery_key);
  if (!key) {
    SetError(PrivateSyncError::kInvalidRecoveryKey);
    NotifyStatusChanged();
    return;
  }

  setup_->vault_key = std::move(*key);
  VerifyVault();
}

void PrivateSyncCoordinator::VerifyVault() {
  busy_ = true;
  SetError(PrivateSyncError::kNone);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&VerifyVaultOnBackgroundSequence,
                     std::make_unique<PrivateSyncTransport>(
                         &*providers_, setup_->provider_id, setup_->vault_uuid),
                     setup_->vault_uuid, setup_->vault_key,
                     setup_->creating_vault, setup_->cancelation),
      base::BindOnce(&PrivateSyncCoordinator::OnVaultVerified,
                     setup_weak_ptr_factory_.GetWeakPtr()));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnVaultVerified(
    base::expected<sync_pb::SyncVaultCheckpoint, SyncVaultStoreError> result) {
  if (!result.has_value()) {
    OnSetupFailed(ToPrivateSyncError(result.error()));
    return;
  }

  // The engine advances the checkpoint once it loads the vault.
  std::optional<std::vector<uint8_t>> encrypted_key =
      setup_->encryptor->EncryptString(
          std::string(base::as_string_view(setup_->vault_key)));
  std::optional<std::vector<uint8_t>> encrypted_checkpoint =
      setup_->encryptor->EncryptString(result->SerializeAsString());
  if (!encrypted_key || !encrypted_checkpoint) {
    OnSetupFailed(PrivateSyncError::kFailed);
    return;
  }

  private_sync_prefs::WriteConfiguration(
      *prefs_, {FindProvider(setup_->provider_id)->kind, setup_->provider_id,
                setup_->vault_uuid, setup_->vault_name,
                std::move(*encrypted_key)},
      *encrypted_checkpoint);
  ResetSetup(PrivateSyncError::kNone);
  UpdateBackend();
}

void PrivateSyncCoordinator::CancelSetup() {
  ResetSetup(PrivateSyncError::kNone);
}

void PrivateSyncCoordinator::SetError(
    PrivateSyncError error,
    std::optional<std::string> provider_message) {
  error_ = error;
  provider_message_ = std::move(provider_message);
}

void PrivateSyncCoordinator::OnSetupFailed(
    PrivateSyncError error,
    std::optional<std::string> provider_message) {
  // Only the provider's own setup cannot be retried from where it failed.
  if (setup_->step == PrivateSyncSetupStep::kConfiguringProvider) {
    ResetSetup(error);
  } else {
    busy_ = false;
  }

  SetError(error, std::move(provider_message));
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnProviderFailed(
    const PrivateSyncProviderHost::Failure& failure) {
  OnSetupFailed(ToPrivateSyncError(failure.error), failure.message);
}

void PrivateSyncCoordinator::ResetSetup(PrivateSyncError error) {
  setup_weak_ptr_factory_.InvalidateWeakPtrs();
  if (setup_) {
    setup_->cancelation->data.Signal();
  }

  if (setup_ && busy_) {
    providers_->CancelRequests(setup_->provider_id);
  }

  setup_.reset();
  busy_ = false;
  SetError(error);
  NotifyStatusChanged();
}

base::OnceCallback<void(PrivateSyncCoordinator::ProviderResponse)>
PrivateSyncCoordinator::Continue(
    void (PrivateSyncCoordinator::*step)(ProviderResponse)) {
  return base::BindOnce(step, setup_weak_ptr_factory_.GetWeakPtr());
}

void PrivateSyncCoordinator::Retry() {
  if (private_sync_prefs::GetBlockedReason(*prefs_) !=
      private_sync_prefs::BlockedReason::kNone) {
    private_sync_prefs::SetBlockedReason(
        *prefs_, private_sync_prefs::BlockedReason::kNone);
    last_error_.reset();
    UpdateBackend();
    NotifyStatusChanged();
  }
}

void PrivateSyncCoordinator::Disconnect() {
  if (private_sync_prefs::IsConfigured(*prefs_)) {
    private_sync_prefs::ClearConfiguration(*prefs_);
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
        base::GetDeletePathRecursivelyCallback(state_directory_));
    last_error_.reset();
    last_checkpoint_.Clear();
    last_state_.reset();
    last_success_ = base::Time();
    UpdateBackend();
    NotifyStatusChanged();
  }
}

void PrivateSyncCoordinator::Shutdown() {
  ResetSetup(PrivateSyncError::kNone);
  receivers_.Clear();
  pages_.Clear();
  providers_observation_.Reset();
  sync_service_observation_.Reset();
}

void PrivateSyncCoordinator::OnProvidersChanged() {
  if (setup_ && !FindProvider(setup_->provider_id)) {
    ResetSetup(PrivateSyncError::kProviderUnavailable);
  }

  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  if (configuration &&
      providers_->GetProviderState(configuration->provider_id) ==
          ProviderState::kReady) {
    TriggerRefresh();
  }

  UpdateBackend();
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnProviderWaitingForUser(
    const std::string& provider_id) {
  if (setup_ && setup_->provider_id == provider_id &&
      setup_->step == PrivateSyncSetupStep::kConfiguringProvider) {
    setup_->provider_waiting_for_user = true;
    NotifyStatusChanged();
  }
}

void PrivateSyncCoordinator::OnVaultChanged(const std::string& provider_id,
                                            const std::string& vault_uuid) {
  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  if (configuration && configuration->provider_id == provider_id &&
      configuration->vault_uuid == vault_uuid) {
    TriggerRefresh();
  }
}

void PrivateSyncCoordinator::OnStateChanged(syncer::SyncService*) {
  NotifyStatusChanged();
}

void PrivateSyncCoordinator::OnSyncShutdown(syncer::SyncService*) {
  sync_service_observation_.Reset();
}

void PrivateSyncCoordinator::OnCheckpointAdvanced(
    const private_sync_prefs::Configuration& configuration,
    std::vector<uint8_t> encrypted_checkpoint) {
  // The engine may report on a configuration that was since replaced.
  if (private_sync_prefs::ReadConfiguration(*prefs_) == configuration) {
    private_sync_prefs::WriteEncryptedCheckpoint(*prefs_, encrypted_checkpoint);
  }
}

void PrivateSyncCoordinator::OnVaultDiagnostics(
    const private_sync_prefs::Configuration& configuration,
    std::optional<SyncVaultStoreError> error,
    const sync_pb::SyncVaultCheckpoint& checkpoint,
    std::optional<syncer::SyncVaultStateDiagnostics> state) {
  if (private_sync_prefs::ReadConfiguration(*prefs_) != configuration) {
    return;
  }

  const bool error_changed = error != last_error_;
  last_error_ = error;
  last_checkpoint_ = checkpoint;
  if (state) {
    last_state_ = state;
    last_success_ = base::Time::Now();
  }

  if (error &&
      GetBlockedReason(*error) != private_sync_prefs::BlockedReason::kNone) {
    private_sync_prefs::SetBlockedReason(*prefs_, GetBlockedReason(*error));
    UpdateBackend();
  }

  if (error_changed || state) {
    NotifyStatusChanged();
  }
}

void PrivateSyncCoordinator::UpdateBackend() {
  syncer::SyncService* sync_service = sync_service_observation_.GetSource();
  if (!sync_service) {
    return;
  }

  const bool configured = private_sync_prefs::IsConfigured(*prefs_);
  const std::optional<syncer::CustomSyncBackendStatus> status =
      configured ? std::make_optional(GetBackendStatus()) : std::nullopt;
  if (status != backend_status_) {
    backend_status_ = status;
    // Provider changes can be reported while the engine is starting.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<PrivateSyncCoordinator> coordinator) {
              if (coordinator &&
                  coordinator->sync_service_observation_.IsObserving()) {
                coordinator->sync_service_observation_.GetSource()
                    ->ReconfigureBackend();
              }
            },
            weak_ptr_factory_.GetWeakPtr()));
  }
}

void PrivateSyncCoordinator::TriggerRefresh() {
  syncer::SyncService* sync_service = sync_service_observation_.GetSource();
  if (sync_service &&
      sync_service->GetSyncBackendType() == syncer::SyncBackendType::kCustom &&
      !sync_service->GetActiveDataTypes().empty()) {
    sync_service->TriggerRefresh(
        syncer::SyncService::TriggerRefreshSource::kExtensionSyncProvider,
        sync_service->GetActiveDataTypes());
  }
}

mojom::PrivateSyncStatusPtr PrivateSyncCoordinator::BuildStatus() const {
  auto status = mojom::PrivateSyncStatus::New();
  for (const Provider& provider : providers_->GetProviders()) {
    status->providers.push_back(mojom::PrivateSyncProvider::New(
        provider.id, provider.name, provider.icon_url));
  }

  status->busy = busy_;
  status->error = error_;
  status->provider_message = provider_message_;
  status->state = mojom::PrivateSyncState::kOff;
  if (setup_) {
    // The provider may be going away, which ends setup.
    const std::optional<Provider> provider = FindProvider(setup_->provider_id);
    auto setup = mojom::PrivateSyncSetup::New();
    setup->provider = mojom::PrivateSyncProvider::New(
        setup_->provider_id, provider ? provider->name : setup_->provider_id,
        provider ? provider->icon_url : GURL());
    setup->step = setup_->step;
    setup->provider_waiting_for_user = setup_->provider_waiting_for_user;
    for (const auto& vault : setup_->vaults) {
      setup->vaults.push_back(vault.Clone());
    }

    setup->suggested_vault_name = prefs_->GetString(prefs::kProfileName);
    if (provider && provider->account_key_reason) {
      setup->key_access_reason = *provider->account_key_reason;
    }

    if (setup_->step == PrivateSyncSetupStep::kSavingRecoveryKey) {
      setup->recovery_key = EncodeRecoveryKey(setup_->vault_key);
    }

    status->setup = std::move(setup);
  }

  std::optional<private_sync_prefs::Configuration> configuration =
      private_sync_prefs::ReadConfiguration(*prefs_);
  if (!configuration) {
    return status;
  }

  const std::optional<Provider> provider =
      FindProvider(configuration->provider_id);
  status->provider = mojom::PrivateSyncProvider::New(
      configuration->provider_id,
      provider ? provider->name : configuration->provider_id,
      provider ? provider->icon_url : GURL());
  status->vault_name = configuration->vault_name;
  if (!last_success_.is_null()) {
    status->last_synced = last_success_;
  }

  if (last_state_) {
    status->item_count = last_state_->entity_count;
    status->stored_bytes = last_state_->payload_bytes;
  }

  status->state = mojom::PrivateSyncState::kPaused;
  const std::optional<ProviderState> provider_state =
      providers_->GetProviderState(configuration->provider_id);
  const syncer::SyncService* sync_service =
      sync_service_observation_.GetSource();
  switch (private_sync_prefs::GetBlockedReason(*prefs_)) {
    case private_sync_prefs::BlockedReason::kIntegrityError:
      status->blocked = true;
      status->error = PrivateSyncError::kIntegrityError;
      return status;
    case private_sync_prefs::BlockedReason::kUnsupportedVersion:
      status->blocked = true;
      status->error = PrivateSyncError::kUnsupportedVersion;
      return status;
    case private_sync_prefs::BlockedReason::kNone:
      break;
  }

  // Chromium's local sync backend, chosen with a switch, takes precedence.
  if (sync_service &&
      sync_service->GetSyncBackendType() == syncer::SyncBackendType::kLocal) {
    return status;
  }

  if (!provider) {
    status->error = PrivateSyncError::kProviderUnavailable;
  } else if (provider_state == ProviderState::kAuthRequired) {
    status->error = PrivateSyncError::kAuthenticationRequired;
  } else if (provider_state == ProviderState::kOffline) {
    status->error = PrivateSyncError::kNetworkError;
  } else if (provider_state == ProviderState::kQuotaExceeded) {
    status->error = PrivateSyncError::kQuotaExceeded;
  } else if (last_error_) {
    status->error = ToPrivateSyncError(*last_error_);
  } else if (sync_service &&
             sync_service->GetTransportState() ==
                 syncer::SyncService::TransportState::ACTIVE &&
             sync_service->GetTypesWithPendingDownloadForInitialSync()
                 .empty()) {
    status->state = mojom::PrivateSyncState::kActive;
  } else {
    status->state = mojom::PrivateSyncState::kStarting;
  }

  return status;
}

std::optional<PrivateSyncProviderHost::Provider>
PrivateSyncCoordinator::FindProvider(const std::string& provider_id) const {
  for (Provider& provider : providers_->GetProviders()) {
    if (provider.id == provider_id) {
      return std::move(provider);
    }
  }

  return std::nullopt;
}

bool PrivateSyncCoordinator::UsesAccountKeys(
    const std::string& provider_id) const {
  std::optional<Provider> provider = FindProvider(provider_id);
  return provider && provider->account_key_reason;
}

void PrivateSyncCoordinator::NotifyStatusChanged() {
  if (pages_.empty()) {
    return;
  }

  mojom::PrivateSyncStatusPtr status = BuildStatus();
  for (auto& page : pages_) {
    page->StatusChanged(status.Clone());
  }
}

}  // namespace browser_sync
