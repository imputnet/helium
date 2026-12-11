// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/importer/source_encryption_keys.h"

#include <windows.h>

#include <wincrypt.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/base64.h"
#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/json_reader.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "base/win/scoped_localalloc.h"

namespace importer {

namespace {

using user_data_importer::SourceEncryptionKey;
using user_data_importer::SourceProfile;

// Reads the Local State of |source|. It sits in the user data directory,
// above the profile, except for browsers like Opera that keep their only
// profile in the user data directory.
std::optional<base::DictValue> ReadLocalState(const SourceProfile& source) {
  base::FilePath path = source.source_path.AppendASCII("Local State");
  if (!base::PathExists(path)) {
    path = source.source_path.DirName().AppendASCII("Local State");
  }
  std::string local_state;
  if (!base::ReadFileToString(path, &local_state)) {
    return std::nullopt;
  }
  return base::JSONReader::ReadDict(local_state, base::JSON_PARSE_RFC);
}

// Chromium keeps its AES-256 key in Local State, encrypted with DPAPI for the
// current user.
std::vector<SourceEncryptionKey> FetchDpapiKey(const SourceProfile& source) {
  std::optional<base::DictValue> dict = ReadLocalState(source);
  const std::string* encoded =
      dict ? dict->FindStringByDottedPath("os_crypt.encrypted_key") : nullptr;
  if (!encoded) {
    return {};
  }

  std::optional<std::vector<uint8_t>> wrapped = base::Base64Decode(*encoded);
  constexpr std::string_view kDpapiPrefix = "DPAPI";
  if (!wrapped || !base::as_string_view(*wrapped).starts_with(kDpapiPrefix)) {
    return {};
  }

  base::span<uint8_t> ciphertext =
      base::span(*wrapped).subspan(kDpapiPrefix.size());
  DATA_BLOB input = {};
  input.pbData = ciphertext.data();
  input.cbData = static_cast<DWORD>(ciphertext.size());
  DATA_BLOB output = {};
  if (!::CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, 0,
                            &output)) {
    return {};
  }
  auto local_alloc = base::win::TakeLocalAlloc(output.pbData);

  SourceEncryptionKey key{
      .prefix = "v10",
      .algorithm = SourceEncryptionKey::Algorithm::kAes256Gcm,
      .key = std::vector<uint8_t>(
          local_alloc.get(), UNSAFE_TODO(local_alloc.get() + output.cbData)),
  };
  if (key.key.size() != 32) {
    return {};
  }

  std::vector<SourceEncryptionKey> keys;
  keys.push_back(std::move(key));
  return keys;
}

}  // namespace

bool CanFetchSourceEncryptionKeys(const SourceProfile& source) {
  return IsChromiumBasedSource(source);
}

// Browsers that use App-Bound Encryption encrypt their cookies with another
// key, which only their own elevation service can unwrap.
bool UsesAppBoundEncryption(const SourceProfile& source) {
  std::optional<base::DictValue> dict = ReadLocalState(source);
  return dict &&
         dict->FindStringByDottedPath("os_crypt.app_bound_encrypted_key");
}

void FetchSourceEncryptionKeys(const SourceProfile& source,
                               SourceEncryptionKeysCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(&FetchDpapiKey, source), std::move(callback));
}

}  // namespace importer
