// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/importer/source_encryption_keys.h"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/task/thread_pool.h"
#include "chrome/common/importer/chrome_importer_utils.h"
#include "components/os_crypt/common/os_crypt_switches.h"
#include "crypto/apple/fake_keychain_v2.h"
#include "crypto/apple/keychain_v2.h"
#include "third_party/boringssl/src/include/openssl/evp.h"

namespace importer {

namespace {

using user_data_importer::SourceEncryptionKey;
using user_data_importer::SourceProfile;

struct KeychainItem {
  std::string_view service;
  std::string_view account;
};

// The login keychain item each browser keeps its "Safe Storage" password in.
std::optional<KeychainItem> GetKeychainItem(const SourceProfile& source) {
  switch (source.importer_type) {
    case user_data_importer::TYPE_CHROME:
      // Chromium is imported with the same type as Chrome.
      if (GetChromiumUserDataFolder().IsParent(source.source_path)) {
        return KeychainItem{"Chromium Safe Storage", "Chromium"};
      }
      return KeychainItem{"Chrome Safe Storage", "Chrome"};
    case user_data_importer::TYPE_EDGE_CHROMIUM:
      return KeychainItem{"Microsoft Edge Safe Storage", "Microsoft Edge"};
    case user_data_importer::TYPE_BRAVE:
      return KeychainItem{"Brave Safe Storage", "Brave"};
    case user_data_importer::TYPE_ARC:
      return KeychainItem{"Arc Safe Storage", "Arc"};
    case user_data_importer::TYPE_VIVALDI:
      return KeychainItem{"Vivaldi Safe Storage", "Vivaldi"};
    case user_data_importer::TYPE_OPERA:
      return KeychainItem{"Opera Safe Storage", "Opera"};
    case user_data_importer::TYPE_YANDEX:
      return KeychainItem{"Yandex Safe Storage", "Yandex"};
    case user_data_importer::TYPE_WHALE:
      return KeychainItem{"Whale Safe Storage", "Whale"};
    case user_data_importer::TYPE_DIA:
      return KeychainItem{"Dia Safe Storage", "Dia"};
    case user_data_importer::TYPE_PERPLEXITY_COMET:
      return KeychainItem{"Comet Safe Storage", "Comet"};
    default:
      return std::nullopt;
  }
}

}  // namespace

bool CanFetchSourceEncryptionKeys(const SourceProfile& source) {
  return GetKeychainItem(source).has_value();
}

namespace {

// Reads |source|'s keychain item, which blocks and may show a prompt.
std::vector<SourceEncryptionKey> FetchKeychainKeys(
    const SourceProfile& source) {
  std::optional<KeychainItem> item = GetKeychainItem(source);
  if (!item) {
    return {};
  }

  // Like OSCrypt, use a fake keychain with a fixed password in tests.
  std::unique_ptr<crypto::apple::FakeKeychainV2> fake_keychain;
  crypto::apple::KeychainV2* keychain =
      &crypto::apple::KeychainV2::GetInstance();
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          os_crypt::switches::kUseMockKeychain)) {
    fake_keychain =
        std::make_unique<crypto::apple::FakeKeychainV2>("test-access-group");
    keychain = fake_keychain.get();
  }

  auto password = keychain->FindGenericPassword(item->service, item->account);
  if (!password.has_value() || password->empty()) {
    return {};
  }

  // Chromium derives its cookie key from the password like this, with another
  // salt and prefix for profiles outside the default user data directory. See
  // the KeychainKeyProviders in chrome/browser/browser_process_impl.cc.
  constexpr struct {
    std::string_view prefix;
    std::string_view salt;
  } kDerivations[] = {{"v10", "saltysalt"}, {"v11", "pepper"}};
  constexpr uint32_t kIterations = 1003;

  std::vector<SourceEncryptionKey> keys;
  for (const auto& derivation : kDerivations) {
    SourceEncryptionKey key{
        .prefix = std::string(derivation.prefix),
        .algorithm = SourceEncryptionKey::Algorithm::kAes128Cbc,
        .key = std::vector<uint8_t>(16),
    };
    if (!PKCS5_PBKDF2_HMAC_SHA1(
            reinterpret_cast<const char*>(password->data()), password->size(),
            reinterpret_cast<const uint8_t*>(derivation.salt.data()),
            derivation.salt.size(), kIterations, key.key.size(),
            key.key.data())) {
      return {};
    }
    keys.push_back(std::move(key));
  }
  return keys;
}

}  // namespace

base::OnceClosure FetchSourceEncryptionKeys(
    const SourceProfile& source,
    SourceEncryptionKeysCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(&FetchKeychainKeys, source), std::move(callback));
  return {};
}

}  // namespace importer
