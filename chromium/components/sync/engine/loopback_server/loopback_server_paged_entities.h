// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_PAGED_ENTITIES_H_
#define COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_PAGED_ENTITIES_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ref.h"
#include "base/time/time.h"

namespace sql {
class Database;
class Statement;
class Transaction;
}  // namespace sql

namespace syncer {

class SyncVaultCryptographer;

// Serialized LoopbackServerEntity records that are kept on disk rather than in
// memory, encrypted with the vault key like the vault's own objects. Only
// IDs, versions and visit times are stored in the clear. The file only lasts
// as long as the store, and any failure is sticky.
class PagedEntityStore {
 public:
  using RecordVisitor = base::FunctionRef<bool(const std::string& id,
                                               std::vector<uint8_t> record)>;

  // An empty path keeps the records in memory.
  PagedEntityStore(const base::FilePath& path,
                   const SyncVaultCryptographer& cryptographer);
  PagedEntityStore(const PagedEntityStore&) = delete;
  PagedEntityStore& operator=(const PagedEntityStore&) = delete;
  ~PagedEntityStore();

  bool failed() const { return failed_; }

  // Groups writes until EndWrites().
  void BeginWrites();
  void EndWrites();

  void Clear();
  void Put(const std::string& id,
           int64_t version,
           std::optional<base::Time> visit_time,
           base::span<const uint8_t> record);
  void Delete(const std::string& id);
  std::optional<std::vector<uint8_t>> Get(const std::string& id);
  size_t Count();
  // Visits up to `limit` records newer than `version`, oldest first, until
  // `visitor` returns false.
  void ForEachNewerThan(int64_t version, size_t limit, RecordVisitor visitor);
  // Visits all records, in no particular order, until `visitor` returns
  // false.
  void ForEach(RecordVisitor visitor);
  // Deletes the records with a visit before `cutoff`, and returns their IDs.
  std::vector<std::string> DeleteVisitsBefore(base::Time cutoff);

 private:
  void Visit(sql::Statement& statement, RecordVisitor visitor);
  std::optional<std::vector<uint8_t>> Decrypt(base::span<const uint8_t> data);

  const raw_ref<const SyncVaultCryptographer> cryptographer_;
  const base::FilePath path_;
  std::unique_ptr<sql::Database> db_;
  std::unique_ptr<sql::Transaction> transaction_;
  bool failed_ = false;
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_LOOPBACK_SERVER_LOOPBACK_SERVER_PAGED_ENTITIES_H_
