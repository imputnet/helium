// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/sync/engine/loopback_server/loopback_server_state_delta.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/compiler_specific.h"
#include "base/memory/raw_span.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "components/sync/base/data_type.h"
#include "components/sync/engine/loopback_server/loopback_server_entity.h"
#include "components/sync/engine/loopback_server/loopback_server_paged_entities.h"
#include "components/sync/engine/loopback_server/loopback_server_state_delta.pb.h"
#include "components/sync/protocol/loopback_server.pb.h"
#include "components/sync/protocol/sync.pb.h"
#include "third_party/protobuf/src/google/protobuf/io/coded_stream.h"
#include "third_party/protobuf/src/google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace syncer {
namespace {

using google::protobuf::MessageLite;
using google::protobuf::io::CodedInputStream;
using google::protobuf::io::CodedOutputStream;
using google::protobuf::io::CopyingInputStreamAdaptor;
using google::protobuf::io::CopyingOutputStreamAdaptor;
using google::protobuf::io::ZeroCopyInputStream;
using google::protobuf::io::ZeroCopyOutputStream;

constexpr uint32_t kFormatVersion = 1;
constexpr size_t kRetainedBookmarkTombstones = 1024;
// Bounds the size of each update response.
constexpr int kGetUpdatesBatchSize = 1000;
// Kept on disk, and loaded by the commands that need it.
constexpr DataType kPagedType = HISTORY;

class ReaderInput final : public google::protobuf::io::CopyingInputStream {
 public:
  explicit ReaderInput(LoopbackServerVaultState::Reader reader)
      : reader_(reader) {}

  int Read(void* buffer, int size) override {
    if (remaining_.empty()) {
      // The reader may free the chunk that `remaining_` still points into.
      remaining_ = {};
      remaining_ = reader_();
    }
    // SAFETY: CopyingInputStream::Read() is given a `buffer` of `size` bytes.
    auto destination = UNSAFE_BUFFERS(base::span(
        static_cast<uint8_t*>(buffer), base::checked_cast<size_t>(size)));
    const size_t count = std::min(remaining_.size(), destination.size());
    destination.copy_prefix_from(remaining_.first(count));
    remaining_ = remaining_.subspan(count);
    return base::checked_cast<int>(count);
  }

 private:
  LoopbackServerVaultState::Reader reader_;
  base::raw_span<const uint8_t> remaining_;
};

class WriterOutput final : public google::protobuf::io::CopyingOutputStream {
 public:
  explicit WriterOutput(LoopbackServerVaultState::Writer writer)
      : writer_(writer) {}

  bool Write(const void* buffer, int size) override {
    // SAFETY: CopyingOutputStream::Write() is given a `buffer` of `size` bytes.
    return writer_(
        UNSAFE_BUFFERS(base::span(static_cast<const uint8_t*>(buffer),
                                  base::checked_cast<size_t>(size))));
  }

 private:
  LoopbackServerVaultState::Writer writer_;
};

enum class RecordResult { kRead, kEnd, kMalformed };

// Rejects records that LoopbackServer would load as something else, such as a
// bookmark without its specialized entity class.
std::unique_ptr<LoopbackServerEntity> CreateEntity(
    const sync_pb::LoopbackServerEntity& record,
    int64_t first_version,
    int64_t last_version_assigned) {
  const sync_pb::SyncEntity& proto = record.entity();
  if (record.type() == sync_pb::LoopbackServerEntity::UNKNOWN ||
      proto.id_string().empty() || proto.version() < first_version ||
      proto.version() > last_version_assigned) {
    return nullptr;
  }
  std::unique_ptr<LoopbackServerEntity> entity =
      LoopbackServerEntity::CreateEntityFromProto(record);
  if (!entity || entity->GetId() != proto.id_string() ||
      static_cast<int64_t>(entity->GetDataType()) != record.data_type() ||
      entity->IsDeleted() != proto.deleted() ||
      (record.type() == sync_pb::LoopbackServerEntity::UNIQUE &&
       (entity->GetDataType() == BOOKMARKS ||
        entity->GetDataType() == NIGORI))) {
    return nullptr;
  }
  return entity;
}

RecordResult ReadRecord(ZeroCopyInputStream& stream, MessageLite& message) {
  const void* data;
  int size;
  if (!stream.Next(&data, &size)) {
    return RecordResult::kEnd;
  }
  stream.BackUp(size);
  // Keep protobuf's int-sized byte counters local to one record.
  CodedInputStream input(&stream);
  int length;
  if (!input.ReadVarintSizeAsInt(&length)) {
    return RecordResult::kMalformed;
  }

  const CodedInputStream::Limit limit = input.PushLimit(length);
  // A record cut short by the end of the payload would still parse.
  if (!message.ParseFromCodedStream(&input) || !input.ConsumedEntireMessage() ||
      input.BytesUntilLimit() != 0) {
    return RecordResult::kMalformed;
  }
  input.PopLimit(limit);
  return RecordResult::kRead;
}

bool WriteRawRecord(ZeroCopyOutputStream& stream,
                    base::span<const uint8_t> record) {
  if (!base::IsValueInRangeForNumericType<int>(record.size())) {
    return false;
  }

  CodedOutputStream output(&stream);
  output.WriteVarint32(static_cast<uint32_t>(record.size()));
  output.WriteRaw(record.data(), base::checked_cast<int>(record.size()));
  return !output.HadError();
}

// History without a visit time is collected right away, and deletions never.
std::optional<base::Time> GetVisitTime(const LoopbackServerEntity& entity) {
  if (entity.IsDeleted()) {
    return std::nullopt;
  }

  return base::Time::FromDeltaSinceWindowsEpoch(
      base::Microseconds(entity.GetHistoryVisitTime().value_or(0)));
}

// The entity version in a LoopbackServer progress token, which may carry a
// migration version before a slash.
int64_t GetTokenVersion(const std::string& token) {
  int64_t version = 0;
  base::StringToInt64(token.substr(token.find('/') + 1), &version);
  return version;
}

bool WriteRecord(ZeroCopyOutputStream& stream, const MessageLite& message) {
  const size_t size = message.ByteSizeLong();
  if (!base::IsValueInRangeForNumericType<int>(size)) {
    return false;
  }
  CodedOutputStream output(&stream);
  output.WriteVarint32(static_cast<uint32_t>(size));
  message.SerializeWithCachedSizes(&output);
  return !output.HadError();
}

}  // namespace

LoopbackServerVaultState::LoopbackServerVaultState(
    const base::FilePath& path,
    const SyncVaultCryptographer& cryptographer)
    : history_(std::make_unique<PagedEntityStore>(path, cryptographer)) {
  // The vault is shared by several clients.
  server_.EnableStrongConsistencyWithConflictDetectionModel();
  server_.SetMaxGetUpdatesBatchSize(kGetUpdatesBatchSize);
}

LoopbackServerVaultState::~LoopbackServerVaultState() = default;

size_t LoopbackServerVaultState::entity_count() {
  return server_.entities_.size() + history_->Count();
}

bool LoopbackServerVaultState::failed() const {
  return history_->failed();
}

net::HttpStatusCode LoopbackServerVaultState::HandleCommand(
    const sync_pb::ClientToServerMessage& message,
    sync_pb::ClientToServerResponse* response) {
  LoadHistory(message);
  if (failed()) {
    return net::HTTP_INTERNAL_SERVER_ERROR;
  }

  // Clearing the server replaces its keys, even when its new birthday falls in
  // the same millisecond.
  const std::vector<std::vector<uint8_t>> keys = server_.keystore_keys_;
  const net::HttpStatusCode status = server_.HandleCommand(message, response);
  if (server_.keystore_keys_ != keys) {
    // The server data was cleared, including what is stored on disk.
    history_->Clear();
  }

  if (!HasChanges()) {
    UnloadHistory();
  }

  return status;
}

void LoopbackServerVaultState::LoadHistory(
    const sync_pb::ClientToServerMessage& message) {
  if (message.has_commit()) {
    for (const sync_pb::SyncEntity& entry : message.commit().entries()) {
      if (GetDataTypeFromSpecifics(entry.specifics()) != kPagedType) {
        continue;
      }

      // New entities get their ID from their client tag.
      const std::string id = entry.version() == 0
                                 ? LoopbackServerEntity::CreateId(
                                       kPagedType, entry.client_tag_hash(),
                                       server_.GetMigrationVersion(kPagedType))
                                 : entry.id_string();
      if (std::optional<std::vector<uint8_t>> record = history_->Get(id)) {
        LoadHistoryRecord(*record);
      }
    }
  }

  if (message.has_get_updates()) {
    for (const sync_pb::DataTypeProgressMarker& marker :
         message.get_updates().from_progress_marker()) {
      if (GetDataTypeFromSpecificsFieldNumber(marker.data_type_id()) !=
          kPagedType) {
        continue;
      }

      // The server sends the oldest changes first, and needs one more to
      // tell that more remain.
      history_->ForEachNewerThan(
          GetTokenVersion(marker.token()), kGetUpdatesBatchSize + 1,
          [&](const std::string&, std::vector<uint8_t> record) {
            LoadHistoryRecord(record);
            return true;
          });
    }
  }
}

void LoopbackServerVaultState::LoadHistoryRecord(
    base::span<const uint8_t> serialized) {
  // Records are encrypted, so a bad one is a bug rather than corruption.
  sync_pb::LoopbackServerEntity record;
  CHECK(record.ParseFromArray(serialized.data(),
                              base::checked_cast<int>(serialized.size())));
  std::unique_ptr<LoopbackServerEntity> entity =
      CreateEntity(record, 0, server_.version_);
  CHECK(entity);

  const std::string id = entity->GetId();
  server_.entities_[id] = std::move(entity);
}

void LoopbackServerVaultState::UnloadHistory() {
  history_->BeginWrites();
  std::erase_if(server_.entities_, [&](const auto& entry) {
    const LoopbackServerEntity& entity = *entry.second;
    if (entity.GetDataType() != kPagedType) {
      return false;
    }

    // The file holds written history, so only newer history changed.
    if (entity.GetVersion() > written_version_) {
      sync_pb::LoopbackServerEntity record;
      entity.SerializeAsLoopbackServerEntity(&record);
      history_->Put(entry.first, entity.GetVersion(), GetVisitTime(entity),
                    base::as_byte_span(record.SerializeAsString()));
    }

    return true;
  });

  history_->EndWrites();
}

void LoopbackServerVaultState::CollectGarbage(base::Time history_cutoff) {
  for (std::string& id : history_->DeleteVisitsBefore(history_cutoff)) {
    removed_entity_ids_.insert(std::move(id));
  }

  std::vector<int64_t> tombstone_versions;
  for (const auto& [id, entity] : server_.entities_) {
    if (entity->GetDataType() == BOOKMARKS && entity->IsDeleted()) {
      tombstone_versions.push_back(entity->GetVersion());
    }
  }

  if (tombstone_versions.size() <= kRetainedBookmarkTombstones) {
    return;
  }
  auto oldest_retained = tombstone_versions.end() - kRetainedBookmarkTombstones;
  std::ranges::nth_element(tombstone_versions, oldest_retained);
  std::erase_if(server_.entities_, [&](const auto& entry) {
    const LoopbackServerEntity& entity = *entry.second;
    if (entity.GetDataType() != BOOKMARKS || !entity.IsDeleted() ||
        entity.GetVersion() >= *oldest_retained) {
      return false;
    }
    server_.bookmark_tombstone_gc_version_ =
        std::max(server_.bookmark_tombstone_gc_version_, entity.GetVersion());
    removed_entity_ids_.insert(entry.first);
    return true;
  });
}

bool LoopbackServerVaultState::HasChanges() const {
  return RequiresSnapshot() || server_.version_ != written_version_ ||
         !removed_entity_ids_.empty();
}

bool LoopbackServerVaultState::RequiresSnapshot() const {
  // A delta can only add keys. Clearing the server replaces them, even when
  // the new birthday falls in the same millisecond.
  const auto& keys = server_.keystore_keys_;
  return server_.store_birthday_ != written_birthday_ ||
         keys.size() < written_keystore_keys_.size() ||
         !std::equal(written_keystore_keys_.begin(),
                     written_keystore_keys_.end(), keys.begin());
}

LoopbackServerVaultState::ReadResult LoopbackServerVaultState::Read(
    Reader reader,
    bool snapshot) {
  ReaderInput source(reader);
  CopyingInputStreamAdaptor stream(&source);
  sync_pb::LoopbackServerStateHeader header;
  if (ReadRecord(stream, header) != RecordResult::kRead ||
      !header.has_format_version()) {
    return ReadResult::kMalformed;
  }
  if (header.format_version() != kFormatVersion) {
    return ReadResult::kUnsupportedVersion;
  }
  if (!header.has_store_birthday() || !header.has_last_version_assigned() ||
      header.snapshot() != snapshot) {
    return ReadResult::kMalformed;
  }

  auto& entities = server_.entities_;
  if (snapshot) {
    entities.clear();
    history_->Clear();
  } else if (header.store_birthday() != server_.store_birthday_ ||
             header.bookmarks_migrated_to_client_tag_hash() !=
                 server_.bookmarks_migrated_to_client_tag_hash_ ||
             header.last_version_assigned() < server_.version_ ||
             header.keystore_keys_size() <
                 static_cast<int>(server_.keystore_keys_.size())) {
    return ReadResult::kMalformed;
  } else {
    // Keys are only added.
    for (size_t i = 0; i < server_.keystore_keys_.size(); ++i) {
      if (!std::ranges::equal(server_.keystore_keys_[i],
                              base::as_byte_span(header.keystore_keys(i)))) {
        return ReadResult::kMalformed;
      }
    }
  }

  history_->BeginWrites();
  const ReadResult result = ReadEntities(stream, header);
  history_->EndWrites();
  if (result != ReadResult::kSuccess) {
    return result;
  }

  server_.store_birthday_ = header.store_birthday();
  server_.bookmarks_migrated_to_client_tag_hash_ =
      header.bookmarks_migrated_to_client_tag_hash();
  server_.version_ = header.last_version_assigned();
  server_.bookmark_tombstone_gc_version_ =
      header.bookmark_tombstone_gc_version();
  server_.keystore_keys_.clear();
  for (const std::string& key : header.keystore_keys()) {
    server_.keystore_keys_.emplace_back(key.begin(), key.end());
  }
  MarkWritten();
  return failed() ? ReadResult::kStorageError : ReadResult::kSuccess;
}

LoopbackServerVaultState::ReadResult LoopbackServerVaultState::ReadEntities(
    ZeroCopyInputStream& stream,
    const sync_pb::LoopbackServerStateHeader& header) {
  for (const std::string& id : header.removed_entity_ids()) {
    if (!server_.entities_.erase(id)) {
      history_->Delete(id);
    }
  }

  // A delta only holds entities that changed after the state it follows.
  const int64_t first_version = header.snapshot() ? 0 : server_.version_ + 1;
  while (true) {
    // Stop downloading the payload once history can't be stored.
    if (failed()) {
      return ReadResult::kStorageError;
    }

    sync_pb::LoopbackServerEntity record;
    const RecordResult result = ReadRecord(stream, record);
    if (result == RecordResult::kEnd) {
      return ReadResult::kSuccess;
    }

    if (result == RecordResult::kMalformed) {
      return ReadResult::kMalformed;
    }

    std::unique_ptr<LoopbackServerEntity> entity =
        CreateEntity(record, first_version, header.last_version_assigned());
    if (!entity) {
      return ReadResult::kMalformed;
    }

    const std::string id = entity->GetId();
    if (entity->GetDataType() == kPagedType) {
      server_.entities_.erase(id);
      history_->Put(id, entity->GetVersion(), GetVisitTime(*entity),
                    base::as_byte_span(record.SerializeAsString()));
    } else {
      server_.entities_[id] = std::move(entity);
    }
  }
}

bool LoopbackServerVaultState::WriteSnapshot(Writer writer) const {
  return Write(/*snapshot=*/true, writer);
}

bool LoopbackServerVaultState::WriteDelta(Writer writer) const {
  CHECK(!RequiresSnapshot());
  return Write(/*snapshot=*/false, writer);
}

void LoopbackServerVaultState::MarkWritten() {
  // This stores the history newer than the written version.
  UnloadHistory();

  written_birthday_ = server_.store_birthday_;
  written_version_ = server_.version_;
  written_keystore_keys_ = server_.keystore_keys_;
  removed_entity_ids_.clear();
}

bool LoopbackServerVaultState::Write(bool snapshot, Writer writer) const {
  sync_pb::LoopbackServerStateHeader header;
  header.set_format_version(kFormatVersion);
  header.set_snapshot(snapshot);
  header.set_store_birthday(server_.store_birthday_);
  header.set_bookmarks_migrated_to_client_tag_hash(
      server_.bookmarks_migrated_to_client_tag_hash_);
  header.set_last_version_assigned(server_.version_);
  header.set_bookmark_tombstone_gc_version(
      server_.bookmark_tombstone_gc_version_);
  for (const std::vector<uint8_t>& key : server_.keystore_keys_) {
    header.add_keystore_keys(key.data(), key.size());
  }
  if (!snapshot) {
    for (const std::string& id : removed_entity_ids_) {
      header.add_removed_entity_ids(id);
    }
  }

  WriterOutput sink(writer);
  CopyingOutputStreamAdaptor stream(&sink);
  if (!WriteRecord(stream, header)) {
    return false;
  }

  if (snapshot) {
    // History that is loaded is written below, possibly changed.
    bool written = true;
    history_->ForEach([&](const std::string& id, std::vector<uint8_t> record) {
      written =
          server_.entities_.contains(id) || WriteRawRecord(stream, record);
      return written;
    });

    if (!written || failed()) {
      return false;
    }
  }

  for (const auto& [id, entity] : server_.entities_) {
    if (!snapshot && entity->GetVersion() <= written_version_) {
      continue;
    }
    sync_pb::LoopbackServerEntity record;
    entity->SerializeAsLoopbackServerEntity(&record);
    if (!WriteRecord(stream, record)) {
      return false;
    }
  }
  return stream.Flush();
}

}  // namespace syncer
