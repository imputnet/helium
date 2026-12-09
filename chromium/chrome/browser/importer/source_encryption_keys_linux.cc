// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/importer/source_encryption_keys.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "build/config/linux/dbus/buildflags.h"
#include "third_party/boringssl/src/include/openssl/evp.h"

#if BUILDFLAG(USE_DBUS)
#include "base/environment.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/nix/xdg_util.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "chrome/common/importer/chrome_importer_utils.h"
#include "chrome/grit/branded_strings.h"
#include "components/dbus/thread_linux/dbus_thread_linux.h"
#include "components/dbus/utils/call_method.h"
#include "components/dbus/utils/check_for_service_and_start.h"
#include "components/dbus/utils/connect_to_signal.h"
#include "components/dbus/utils/name_has_owner.h"
#include "components/dbus/utils/variant.h"
#include "dbus/bus.h"
#include "dbus/object_path.h"
#include "dbus/object_proxy.h"
#include "ui/base/l10n/l10n_util.h"
#endif

namespace importer {

namespace {

using user_data_importer::SourceEncryptionKey;
using user_data_importer::SourceProfile;

#if BUILDFLAG(USE_DBUS)
constexpr char kSecretServiceName[] = "org.freedesktop.secrets";
constexpr char kSecretServicePath[] = "/org/freedesktop/secrets";
constexpr char kSecretServiceInterface[] = "org.freedesktop.Secret.Service";
constexpr char kSecretSessionInterface[] = "org.freedesktop.Secret.Session";
constexpr char kSecretPromptInterface[] = "org.freedesktop.Secret.Prompt";
constexpr char kKWalletInterface[] = "org.kde.KWallet";

// Long enough for the user to type the wallet's password.
constexpr base::TimeDelta kKWalletOpenTimeout = base::Minutes(5);

// Where a browser keeps the password that its "v11" cookie key is derived
// from: a Secret Service item, or a KWallet entry.
struct KeyringItem {
  const char* app_name;  // The Secret Service item's "application" attribute.
  const char* kwallet_folder;
  const char* kwallet_key;
};

// The names that each browser's Linux build uses. Vivaldi shares Chrome's
// item, and Edge, Opera and Yandex share Chromium's.
std::optional<KeyringItem> GetKeyringItem(const SourceProfile& source) {
  static constexpr KeyringItem kChrome{"chrome", "Chrome Keys",
                                       "Chrome Safe Storage"};
  static constexpr KeyringItem kChromium{"chromium", "Chromium Keys",
                                         "Chromium Safe Storage"};
  static constexpr KeyringItem kBrave{"brave", "Brave Keys",
                                      "Brave Safe Storage"};
  switch (source.importer_type) {
    case user_data_importer::TYPE_CHROME:
      return GetChromiumUserDataFolder().IsParent(source.source_path)
                 ? kChromium
                 : kChrome;
    case user_data_importer::TYPE_VIVALDI:
      return kChrome;
    case user_data_importer::TYPE_BRAVE:
      return kBrave;
    case user_data_importer::TYPE_EDGE_CHROMIUM:
    case user_data_importer::TYPE_OPERA:
    case user_data_importer::TYPE_YANDEX:
      return kChromium;
    default:
      return std::nullopt;
  }
}

#endif

std::optional<SourceEncryptionKey> DeriveKey(std::string prefix,
                                             std::string_view password) {
  constexpr std::string_view kSalt = "saltysalt";
  SourceEncryptionKey key{
      .prefix = std::move(prefix),
      .algorithm = SourceEncryptionKey::Algorithm::kAes128Cbc,
      .key = std::vector<uint8_t>(16),
  };
  if (!PKCS5_PBKDF2_HMAC_SHA1(
          password.data(), password.size(),
          reinterpret_cast<const uint8_t*>(kSalt.data()), kSalt.size(),
          /*iterations=*/1, key.key.size(), key.key.data())) {
    return std::nullopt;
  }
  return key;
}

#if BUILDFLAG(USE_DBUS)
// A keyring that a browser's password can be in: the Secret Service, or the
// KWallet daemon of a KDE version.
struct Keyring {
  const char* kwallet_service;  // Null for the Secret Service.
  const char* kwallet_path;

  friend bool operator==(const Keyring&, const Keyring&) = default;
};

constexpr Keyring kSecretService = {nullptr, nullptr};
constexpr Keyring kKWallet4 = {"org.kde.kwalletd", "/modules/kwalletd"};
constexpr Keyring kKWallet5 = {"org.kde.kwalletd5", "/modules/kwalletd5"};
constexpr Keyring kKWallet6 = {"org.kde.kwalletd6", "/modules/kwalletd6"};

// Reads a browser's password from the keyring the desktop uses, as
// FreedesktopSecretKeyProvider does, then from the other keyrings that are
// running, since the browser may have used another one after a change of
// desktop or with --password-store, leaving its old password behind. Unlike
// FreedesktopSecretKeyProvider, this never creates the password when it's
// missing, since it isn't Helium's.
class KeyringReader : public base::RefCounted<KeyringReader> {
 public:
  // Called with the passwords found, the desktop keyring's first.
  using Callback = base::OnceCallback<void(std::vector<std::string>)>;

  static base::OnceClosure Read(const KeyringItem& item, Callback callback) {
    auto reader =
        base::MakeRefCounted<KeyringReader>(item, std::move(callback));
    reader->Start();
    return base::BindOnce(&KeyringReader::Cancel, std::move(reader));
  }

  KeyringReader(const KeyringItem& item, Callback callback)
      : item_(item),
        callback_(std::move(callback)),
        bus_(dbus_thread_linux::GetSharedSessionBus()),
        app_id_(l10n_util::GetStringUTF8(IDS_PRODUCT_NAME)) {}

  KeyringReader(const KeyringReader&) = delete;
  KeyringReader& operator=(const KeyringReader&) = delete;

 private:
  friend class base::RefCounted<KeyringReader>;

  ~KeyringReader() = default;

  void Cancel() {
    if (!callback_) {
      return;
    }

    callback_.Reset();
    passwords_.clear();
    CloseKeyring();
  }

  void Start() {
    auto env = base::Environment::Create();
    switch (base::nix::GetDesktopEnvironment(env.get())) {
      case base::nix::DESKTOP_ENVIRONMENT_KDE3:
      case base::nix::DESKTOP_ENVIRONMENT_KDE4:
        keyrings_ = {kKWallet4};
        break;
      case base::nix::DESKTOP_ENVIRONMENT_KDE5:
        keyrings_ = {kKWallet5};
        break;
      case base::nix::DESKTOP_ENVIRONMENT_KDE6:
        keyrings_ = {kKWallet6};
        break;
      default:
        break;
    }
    // Then the others the browser could have been told to use with
    // --password-store.
    for (const Keyring& keyring : {kSecretService, kKWallet6, kKWallet5}) {
      if (!std::ranges::contains(keyrings_, keyring)) {
        keyrings_.push_back(keyring);
      }
    }
    ReadNextKeyring();
  }

  // Moves on to the next keyring once done with this one. Only the desktop's
  // own keyring is started if it isn't running, so that this doesn't set up a
  // keyring the user doesn't use.
  void ReadNextKeyring() {
    CloseKeyring();
    if (next_keyring_ == keyrings_.size()) {
      Finish();
      return;
    }
    const Keyring keyring = keyrings_[next_keyring_++];
    const std::string service =
        keyring.kwallet_service ? keyring.kwallet_service : kSecretServiceName;
    auto on_available = base::BindOnce(&KeyringReader::OnKeyringAvailable,
                                       weak_factory_.GetWeakPtr(), keyring);
    if (next_keyring_ == 1) {
      dbus_utils::CheckForServiceAndStart(bus_, service,
                                          std::move(on_available));
    } else {
      dbus_utils::NameHasOwner(bus_.get(), service, std::move(on_available));
    }
  }

  void OnKeyringAvailable(Keyring keyring, std::optional<bool> available) {
    if (!available.value_or(false)) {
      ReadNextKeyring();
    } else if (keyring.kwallet_service) {
      ReadKWallet(keyring);
    } else {
      ReadSecretService();
    }
  }

  // Ends the attempt at the current keyring, dropping its pending replies.
  void CloseKeyring() {
    weak_factory_.InvalidateWeakPtrs();
    if (!prompt_path_.value().empty()) {
      if (!callback_) {
        dbus_utils::CallMethod<"", "">(
            bus_->GetObjectProxy(kSecretServiceName, prompt_path_),
            kSecretPromptInterface, "Dismiss", base::DoNothing());
      }

      bus_->RemoveObjectProxy(kSecretServiceName, prompt_path_,
                              base::DoNothing());
      prompt_path_ = dbus::ObjectPath();
    }
    if (service_owner_callback_) {
      bus_->UnlistenForServiceOwnerChange(kSecretServiceName,
                                          service_owner_callback_);
      service_owner_callback_.Reset();
    }
    if (session_proxy_) {
      dbus_utils::CallMethod<"", "">(session_proxy_, kSecretSessionInterface,
                                     "Close", base::DoNothing());
      session_proxy_ = nullptr;
    }
    if (kwallet_handle_) {
      constexpr bool kForce = false;
      dbus_utils::CallMethod<"ibs", "i">(kwallet_proxy_, kKWalletInterface,
                                         "close", base::DoNothing(),
                                         *kwallet_handle_, kForce, app_id_);
      kwallet_handle_.reset();
    }
  }

  void AddPassword(std::string password) {
    passwords_.push_back(std::move(password));
    ReadNextKeyring();
  }

  void Finish() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    CloseKeyring();
    std::move(callback_).Run(std::move(passwords_));
  }

  // Secret Service: open a session, find the browser's item, unlock it if
  // needed (which may show a prompt) and read its secret.

  dbus::ObjectProxy* service_proxy() {
    return bus_->GetObjectProxy(kSecretServiceName,
                                dbus::ObjectPath(kSecretServicePath));
  }

  void ReadSecretService() {
    dbus_utils::CallMethod<"sv", "vo">(
        service_proxy(), kSecretServiceInterface, "OpenSession",
        base::BindOnce(&KeyringReader::OnOpenSession, this), "plain",
        dbus_utils::Variant::Wrap<"s">(""));
  }

  void OnOpenSession(dbus_utils::CallMethodResultSig<"vo"> reply) {
    if (!reply.has_value()) {
      if (callback_) {
        ReadNextKeyring();
      }

      return;
    }

    session_proxy_ =
        bus_->GetObjectProxy(kSecretServiceName, std::get<1>(reply.value()));
    if (!callback_) {
      CloseKeyring();
      return;
    }

    std::map<std::string, std::string> attributes{
        {"application", item_.app_name}};
    dbus_utils::CallMethod<"a{ss}", "aoao">(
        service_proxy(), kSecretServiceInterface, "SearchItems",
        base::BindOnce(&KeyringReader::OnSearchItems,
                       weak_factory_.GetWeakPtr()),
        attributes);
  }

  void OnSearchItems(dbus_utils::CallMethodResultSig<"aoao"> reply) {
    if (!reply.has_value()) {
      ReadNextKeyring();
      return;
    }
    const auto& [unlocked, locked] = reply.value();
    if (unlocked.size() + locked.size() > 1) {
      ReadNextKeyring();
    } else if (!unlocked.empty()) {
      GetSecret(unlocked.front());
    } else if (!locked.empty() && passwords_.empty()) {
      item_path_ = locked.front();
      dbus_utils::CallMethod<"ao", "aoo">(
          service_proxy(), kSecretServiceInterface, "Unlock",
          base::BindOnce(&KeyringReader::OnUnlock, this),
          std::vector<dbus::ObjectPath>{item_path_});
    } else {
      ReadNextKeyring();
    }
  }

  void OnUnlock(dbus_utils::CallMethodResultSig<"aoo"> reply) {
    if (!callback_) {
      if (reply.has_value() && std::get<1>(reply.value()).value() != "/") {
        prompt_path_ = std::get<1>(reply.value());
        CloseKeyring();
      }

      return;
    }

    if (!reply.has_value()) {
      ReadNextKeyring();
      return;
    }
    const auto& [unlocked, prompt] = reply.value();
    if (prompt.value() == "/") {
      if (unlocked.empty()) {
        ReadNextKeyring();
      } else {
        GetSecret(item_path_);
      }
      return;
    }

    // The prompt's signal never comes if the Secret Service goes away in the
    // meantime.
    service_owner_callback_ =
        base::BindRepeating(&KeyringReader::OnSecretServiceOwnerChanged,
                            weak_factory_.GetWeakPtr());
    bus_->ListenForServiceOwnerChange(kSecretServiceName,
                                      service_owner_callback_);
    prompt_path_ = prompt;
    auto* prompt_proxy = bus_->GetObjectProxy(kSecretServiceName, prompt);
    dbus_utils::ConnectToSignal<"bv">(
        prompt_proxy, kSecretPromptInterface, "Completed",
        base::BindRepeating(&KeyringReader::OnPromptCompleted,
                            weak_factory_.GetWeakPtr()),
        base::BindOnce(&KeyringReader::OnSignalConnected,
                       weak_factory_.GetWeakPtr()));
    dbus_utils::CallMethod<"s", "">(
        prompt_proxy, kSecretPromptInterface, "Prompt",
        base::BindOnce(&KeyringReader::OnPromptShown,
                       weak_factory_.GetWeakPtr()),
        "");
  }

  void OnPromptShown(dbus_utils::CallMethodResultSig<""> reply) {
    if (!reply.has_value()) {
      ReadNextKeyring();
    }
  }

  void OnPromptCompleted(dbus_utils::ConnectToSignalResultSig<"bv"> result) {
    if (!result.has_value() || std::get<0>(result.value())) {
      // The user dismissed the prompt.
      Finish();
      return;
    }
    GetSecret(item_path_);
  }

  void OnSecretServiceOwnerChanged(const std::string& owner) {
    if (owner.empty()) {
      ReadNextKeyring();
    }
  }

  void GetSecret(const dbus::ObjectPath& item) {
    dbus_utils::CallMethod<"aoo", "a{o(oayays)}">(
        service_proxy(), kSecretServiceInterface, "GetSecrets",
        base::BindOnce(&KeyringReader::OnGetSecrets, weak_factory_.GetWeakPtr(),
                       item),
        std::vector<dbus::ObjectPath>{item}, session_proxy_->object_path());
  }

  void OnGetSecrets(dbus::ObjectPath item,
                    dbus_utils::CallMethodResultSig<"a{o(oayays)}"> reply) {
    if (!reply.has_value()) {
      ReadNextKeyring();
      return;
    }
    const auto& secrets = std::get<0>(reply.value());
    auto it = secrets.find(item);
    if (it == secrets.end() || std::get<2>(it->second).empty()) {
      ReadNextKeyring();
      return;
    }
    const auto& value = std::get<2>(it->second);
    AddPassword(std::string(value.begin(), value.end()));
  }

  // KWallet: open the network wallet (which may show a prompt) and read the
  // browser's entry.

  void ReadKWallet(const Keyring& keyring) {
    kwallet_proxy_ = bus_->GetObjectProxy(
        keyring.kwallet_service, dbus::ObjectPath(keyring.kwallet_path));
    dbus_utils::CallMethod<"", "b">(
        kwallet_proxy_, kKWalletInterface, "isEnabled",
        base::BindOnce(&KeyringReader::OnKWalletIsEnabled,
                       weak_factory_.GetWeakPtr()));
  }

  void OnKWalletIsEnabled(dbus_utils::CallMethodResultSig<"b"> enabled) {
    if (!enabled.has_value() || !std::get<0>(enabled.value())) {
      ReadNextKeyring();
      return;
    }
    dbus_utils::CallMethod<"", "s">(
        kwallet_proxy_, kKWalletInterface, "networkWallet",
        base::BindOnce(&KeyringReader::OnKWalletNetworkWallet,
                       weak_factory_.GetWeakPtr()));
  }

  void OnKWalletNetworkWallet(dbus_utils::CallMethodResultSig<"s"> wallet) {
    if (!wallet.has_value()) {
      ReadNextKeyring();
      return;
    }
    const auto& name = std::get<0>(wallet.value());
    if (passwords_.empty()) {
      OpenKWallet(name);
      return;
    }

    dbus_utils::CallMethod<"s", "b">(
        kwallet_proxy_, kKWalletInterface, "isOpen",
        base::BindOnce(&KeyringReader::OnKWalletIsOpen,
                       weak_factory_.GetWeakPtr(), name),
        name);
  }

  void OnKWalletIsOpen(const std::string& name,
                       dbus_utils::CallMethodResultSig<"b"> open) {
    if (!open.has_value() || !std::get<0>(open.value())) {
      ReadNextKeyring();
      return;
    }

    OpenKWallet(name);
  }

  void OpenKWallet(const std::string& name) {
    // Opening the wallet may show a password prompt, so wait for the user.
    // Unlike "openAsync", whose signal never comes when unlocking fails,
    // "open" always answers, but still give up in case KWallet hangs.
    dbus_utils::CallMethod<"sxs", "i">(
        kwallet_proxy_, kKWalletInterface, "open", kKWalletOpenTimeout,
        base::BindOnce(&KeyringReader::OnKWalletOpened, this), name, int64_t{0},
        app_id_);
  }

  void OnKWalletOpened(dbus_utils::CallMethodResultSig<"i"> handle) {
    if (handle.has_value() && std::get<0>(handle.value()) >= 0) {
      kwallet_handle_ = std::get<0>(handle.value());
    }

    if (!callback_) {
      CloseKeyring();
      return;
    }

    if (!kwallet_handle_) {
      Finish();
      return;
    }

    dbus_utils::CallMethod<"isss", "s">(
        kwallet_proxy_, kKWalletInterface, "readPassword",
        base::BindOnce(&KeyringReader::OnKWalletReadPassword,
                       weak_factory_.GetWeakPtr()),
        *kwallet_handle_, item_.kwallet_folder, item_.kwallet_key, app_id_);
  }

  void OnKWalletReadPassword(dbus_utils::CallMethodResultSig<"s"> password) {
    if (!password.has_value() || std::get<0>(password.value()).empty()) {
      ReadNextKeyring();
      return;
    }
    AddPassword(std::get<0>(password.value()));
  }

  void OnSignalConnected(const std::string& interface_name,
                         const std::string& signal_name,
                         bool connected) {
    if (!connected) {
      ReadNextKeyring();
    }
  }

  const KeyringItem item_;
  Callback callback_;
  scoped_refptr<dbus::Bus> bus_;
  const std::string app_id_;

  raw_ptr<dbus::ObjectProxy> session_proxy_ = nullptr;
  dbus::ObjectPath item_path_;
  dbus::ObjectPath prompt_path_;
  raw_ptr<dbus::ObjectProxy> kwallet_proxy_ = nullptr;
  std::optional<int32_t> kwallet_handle_;
  dbus::Bus::ServiceOwnerChangeCallback service_owner_callback_;
  std::vector<Keyring> keyrings_;
  size_t next_keyring_ = 0;
  std::vector<std::string> passwords_;

  SEQUENCE_CHECKER(sequence_checker_);
  // Invalidated whenever an attempt at a keyring ends.
  base::WeakPtrFactory<KeyringReader> weak_factory_{this};
};

void OnKeyringPasswords(std::vector<SourceEncryptionKey> keys,
                        SourceEncryptionKeysCallback callback,
                        std::vector<std::string> passwords) {
  // Each value is decrypted with whichever of these keys works.
  for (const std::string& password : passwords) {
    if (std::optional<SourceEncryptionKey> key = DeriveKey("v11", password)) {
      keys.push_back(std::move(*key));
    }
  }
  std::move(callback).Run(std::move(keys));
}
#endif

}  // namespace

bool CanFetchSourceEncryptionKeys(const SourceProfile& source) {
  // Whale encrypts its cookies with a scheme of its own ("w12").
  return IsChromiumBasedSource(source) &&
         source.importer_type != user_data_importer::TYPE_WHALE;
}

base::OnceClosure FetchSourceEncryptionKeys(
    const SourceProfile& source,
    SourceEncryptionKeysCallback callback) {
  // Without a keyring, Chromium derives its "v10" key from a fixed password,
  // see components/os_crypt/async/browser/posix_key_provider.cc.
  std::vector<SourceEncryptionKey> keys;
  if (std::optional<SourceEncryptionKey> key = DeriveKey("v10", "peanuts")) {
    keys.push_back(std::move(*key));
  }

#if BUILDFLAG(USE_DBUS)
  if (auto item = GetKeyringItem(source)) {
    return KeyringReader::Read(
        *item, base::BindOnce(&OnKeyringPasswords, std::move(keys),
                              std::move(callback)));
  }
#endif

  std::move(callback).Run(std::move(keys));
  return {};
}

}  // namespace importer
