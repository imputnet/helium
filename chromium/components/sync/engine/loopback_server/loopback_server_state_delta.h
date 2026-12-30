// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_STATE_DELTA_H_
#define COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_STATE_DELTA_H_

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/function_ref.h"
#include "base/time/time.h"
#include "components/sync/engine/loopback_server/loopback_server.h"
#include "net/http/http_status_code.h"

namespace google::protobuf::io {
class ZeroCopyInputStream;
}  // namespace google::protobuf::io

namespace sync_pb {
class ClientToServerMessage;
class ClientToServerResponse;
class LoopbackServerStateHeader;
}  // namespace sync_pb

namespace syncer {

class PagedEntityStore;
class SyncVaultCryptographer;

// A LoopbackServer whose state is stored as a sequence of payloads: complete
// snapshots, and deltas holding the entities whose version changed since the
// previous payload.
//
// History, which holds most entities, is kept in an encrypted file at `path`
// instead of in memory. Each command loads only the history it can affect.
class LoopbackServerVaultState {
 public:
  // Returns the next part of a payload, or an empty span at its end. The span
  // must remain valid until the next call.
  using Reader = base::FunctionRef<base::span<const uint8_t>()>;
  // Consumes the next part of a payload; returns false to abort writing.
  using Writer = base::FunctionRef<bool(base::span<const uint8_t>)>;

  enum class ReadResult {
    kSuccess,
    kMalformed,
    kUnsupportedVersion,
    kStorageError,
  };

  // An empty `path` keeps history in memory.
  LoopbackServerVaultState(const base::FilePath& path,
                           const SyncVaultCryptographer& cryptographer);
  LoopbackServerVaultState(const LoopbackServerVaultState&) = delete;
  LoopbackServerVaultState& operator=(const LoopbackServerVaultState&) = delete;
  ~LoopbackServerVaultState();

  size_t entity_count();
  // Whether storing history failed; the state must then be discarded.
  bool failed() const;

  // Handles a Sync command. Call MarkWritten() once its changes are stored.
  net::HttpStatusCode HandleCommand(
      const sync_pb::ClientToServerMessage& message,
      sync_pb::ClientToServerResponse* response);

  // Removes history older than `history_cutoff`, and all but the newest
  // bookmark tombstones. Clients behind those receive a full bookmark update.
  void CollectGarbage(base::Time history_cutoff);

  // Whether the server changed since the last payload was read or written.
  bool HasChanges() const;
  // Whether the changes must be written as a snapshot.
  bool RequiresSnapshot() const;

  // Applies a snapshot, or a delta when `snapshot` is false. The state must be
  // discarded on failure.
  ReadResult Read(Reader reader, bool snapshot);
  // Writes a snapshot or delta. Call MarkWritten() once it has been stored.
  bool WriteSnapshot(Writer writer) const;
  bool WriteDelta(Writer writer) const;
  void MarkWritten();

 private:
  ReadResult ReadEntities(google::protobuf::io::ZeroCopyInputStream& stream,
                          const sync_pb::LoopbackServerStateHeader& header);
  bool Write(bool snapshot, Writer writer) const;
  // Moves the history that `message` may affect into the server.
  void LoadHistory(const sync_pb::ClientToServerMessage& message);
  void LoadHistoryRecord(base::span<const uint8_t> record);
  // Moves history from the server back to the file, storing changes.
  void UnloadHistory();

  LoopbackServer server_;
  const std::unique_ptr<PagedEntityStore> history_;
  // The state at the last payload. A new server has none, so its first
  // payload is a snapshot.
  int64_t written_birthday_ = 0;
  int64_t written_version_ = 0;
  std::vector<std::vector<uint8_t>> written_keystore_keys_;
  std::set<std::string> removed_entity_ids_;
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_STATE_DELTA_H_
