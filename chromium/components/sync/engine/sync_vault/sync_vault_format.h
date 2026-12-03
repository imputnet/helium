// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_FORMAT_H_
#define COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_FORMAT_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/types/expected.h"
#include "components/sync/engine/sync_vault/sync_vault.pb.h"
#include "components/sync/engine/sync_vault/sync_vault_limits.h"

namespace syncer {

inline constexpr uint32_t kSyncVaultFormatVersion = 1;
inline constexpr size_t kSyncVaultObjectDigestBytes = 32;
// The maximum number of commits in an epoch.
inline constexpr uint64_t kSyncVaultEpochCommitTarget = 64;

enum class SyncVaultFormatError {
  kMalformed,
  kUnsupportedVersion,
};

// Parses a decrypted object and checks the invariants the store relies on.
base::expected<sync_pb::SyncVaultHead, SyncVaultFormatError> ParseSyncVaultHead(
    base::span<const uint8_t> serialized);
base::expected<sync_pb::SyncVaultCommit, SyncVaultFormatError>
ParseSyncVaultCommit(base::span<const uint8_t> serialized);
std::optional<sync_pb::SyncVaultCheckpoint> ParseSyncVaultCheckpoint(
    std::string_view serialized);

// Whether `child` directly follows `parent`, which was loaded from
// `parent_digest`.
bool IsValidSyncVaultCommitTransition(std::string_view parent_digest,
                                      const sync_pb::SyncVaultCommit& parent,
                                      const sync_pb::SyncVaultCommit& child);

// Provider object identifiers for immutable objects are their hex-encoded
// ciphertext digests.
std::string GetSyncVaultObjectId(std::string_view digest);

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_SYNC_VAULT_SYNC_VAULT_FORMAT_H_
