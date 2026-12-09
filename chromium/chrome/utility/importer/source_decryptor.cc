// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/utility/importer/source_decryptor.h"

#include <algorithm>
#include <array>

#include "base/containers/span.h"
#include "base/strings/string_view_util.h"
#include "crypto/aead.h"
#include "crypto/aes_cbc.h"

using user_data_importer::SourceEncryptionKey;

std::optional<std::string> DecryptSourceValue(
    std::string_view encrypted,
    const std::vector<SourceEncryptionKey>& keys,
    std::string_view plaintext_prefix) {
  for (const SourceEncryptionKey& key : keys) {
    if (!encrypted.starts_with(key.prefix)) {
      continue;
    }

    base::span<const uint8_t> ciphertext =
        base::as_byte_span(encrypted).subspan(key.prefix.size());
    std::optional<std::vector<uint8_t>> plaintext;
    switch (key.algorithm) {
      case SourceEncryptionKey::Algorithm::kAes128Cbc: {
        if (plaintext_prefix.empty() &&
            std::ranges::any_of(keys, [&](const auto& other) {
              return other.prefix == key.prefix && other.key != key.key;
            })) {
          return std::nullopt;
        }

        // Chromium uses a fixed IV of 16 spaces with these keys.
        std::array<uint8_t, crypto::aes_cbc::kBlockSize> iv;
        iv.fill(' ');
        plaintext = crypto::aes_cbc::Decrypt(key.key, iv, ciphertext);
        break;
      }
      case SourceEncryptionKey::Algorithm::kAes256Gcm: {
        // The nonce comes first, then the ciphertext and its tag.
        const size_t nonce_size =
            crypto::aead::NonceSizeFor(crypto::aead::AES_256_GCM);
        if (ciphertext.size() < nonce_size) {
          continue;
        }
        auto [nonce, sealed] = ciphertext.split_at(nonce_size);
        plaintext = crypto::aead::Open(crypto::aead::AES_256_GCM, key.key,
                                       sealed, nonce, {});
        break;
      }
    }

    // A wrong key can still give well-padded output now and then, which the
    // prefix catches.
    if (!plaintext ||
        !base::as_string_view(*plaintext).starts_with(plaintext_prefix)) {
      continue;
    }
    return std::string(
        base::as_string_view(*plaintext).substr(plaintext_prefix.size()));
  }
  return std::nullopt;
}
