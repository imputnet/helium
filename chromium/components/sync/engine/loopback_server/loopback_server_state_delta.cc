// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/sync/engine/loopback_server/loopback_server_state_delta.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/compiler_specific.h"
#include "base/memory/raw_span.h"
#include "base/numerics/safe_conversions.h"
#include "components/sync/engine/loopback_server/loopback_server_entity.h"
#include "components/sync/engine/loopback_server/loopback_server_state_delta.pb.h"
#include "components/sync/protocol/loopback_server.pb.h"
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

LoopbackServerVaultState::LoopbackServerVaultState() {
  // The vault is shared by several clients.
  server_.EnableStrongConsistencyWithConflictDetectionModel();
  server_.SetMaxGetUpdatesBatchSize(kGetUpdatesBatchSize);
}

LoopbackServerVaultState::~LoopbackServerVaultState() = default;

void LoopbackServerVaultState::CollectGarbage(base::Time history_cutoff) {
  const int64_t cutoff_micros =
      history_cutoff.ToDeltaSinceWindowsEpoch().InMicroseconds();
  std::vector<int64_t> tombstone_versions;
  std::erase_if(server_.entities_, [&](const auto& entry) {
    const LoopbackServerEntity& entity = *entry.second;
    if (entity.GetDataType() == BOOKMARKS && entity.IsDeleted()) {
      tombstone_versions.push_back(entity.GetVersion());
    }
    if (entity.GetDataType() != HISTORY || entity.IsDeleted()) {
      return false;
    }
    const std::optional<int64_t> visit_time = entity.GetHistoryVisitTime();
    if (visit_time && *visit_time >= cutoff_micros) {
      return false;
    }
    removed_entity_ids_.insert(entry.first);
    return true;
  });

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
  for (const std::string& id : header.removed_entity_ids()) {
    entities.erase(id);
  }

  // A delta only holds entities that changed after the state it follows.
  const int64_t first_version = snapshot ? 0 : server_.version_ + 1;
  while (true) {
    sync_pb::LoopbackServerEntity record;
    const RecordResult result = ReadRecord(stream, record);
    if (result == RecordResult::kEnd) {
      break;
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
    entities[id] = std::move(entity);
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
  return ReadResult::kSuccess;
}

bool LoopbackServerVaultState::WriteSnapshot(Writer writer) const {
  return Write(/*snapshot=*/true, writer);
}

bool LoopbackServerVaultState::WriteDelta(Writer writer) const {
  CHECK(!RequiresSnapshot());
  return Write(/*snapshot=*/false, writer);
}

void LoopbackServerVaultState::MarkWritten() {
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
