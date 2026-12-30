// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/sync/engine/loopback_server/loopback_server_paged_entities.h"

#include <utility>

#include "base/files/file_util.h"
#include "base/numerics/safe_conversions.h"
#include "components/sync/engine/sync_vault/sync_vault_cryptographer.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "sql/transaction.h"

namespace syncer {

namespace {

// Keeps the page cache, and so memory use, small.
constexpr int kCachePages = 128;

// Records from an earlier session are not trusted, as the state is always
// read from the vault first, so the file starts empty.
bool OpenFile(sql::Database& db, const base::FilePath& path) {
  return base::CreateDirectory(path.DirName()) && sql::Database::Delete(path) &&
         db.Open(path);
}

// A failed write is not rolled back; it discards the whole state.
bool CreateSchema(sql::Database& db) {
  return db.Execute("PRAGMA journal_mode=OFF") &&
         db.Execute(
             "CREATE TABLE entities(id TEXT PRIMARY KEY NOT NULL, version "
             "INTEGER NOT NULL, visit_time INTEGER, record BLOB NOT NULL)") &&
         db.Execute("CREATE INDEX entities_version ON entities(version)") &&
         db.Execute("CREATE INDEX entities_visit_time ON entities(visit_time)");
}

}  // namespace

PagedEntityStore::PagedEntityStore(const base::FilePath& path,
                                   const SyncVaultCryptographer& cryptographer)
    : cryptographer_(cryptographer),
      path_(path),
      db_(std::make_unique<sql::Database>(
          // Nothing in the file outlives the session, so it is never synced.
          sql::DatabaseOptions()
              .set_exclusive_locking(true)
              .set_cache_size(kCachePages)
              .set_mmap_enabled(false)
              .set_no_sync(true),
          sql::Database::Tag("PrivateSync"))) {
  failed_ = !(path_.empty() ? db_->OpenInMemory() : OpenFile(*db_, path_)) ||
            !CreateSchema(*db_);
}

PagedEntityStore::~PagedEntityStore() {
  transaction_.reset();
  db_.reset();

  // The file never outlives the store, even when opening it failed.
  if (!path_.empty()) {
    sql::Database::Delete(path_);
  }
}

void PagedEntityStore::BeginWrites() {
  CHECK(!transaction_);
  transaction_ = std::make_unique<sql::Transaction>(db_.get());
  if (!transaction_->Begin()) {
    failed_ = true;
    transaction_.reset();
  }
}

void PagedEntityStore::EndWrites() {
  if (transaction_) {
    failed_ |= !transaction_->Commit();
    transaction_.reset();
  }
}

void PagedEntityStore::Clear() {
  failed_ |= !db_->Execute("DELETE FROM entities");
}

void PagedEntityStore::Put(const std::string& id,
                           int64_t version,
                           std::optional<base::Time> visit_time,
                           base::span<const uint8_t> record) {
  if (failed_) {
    return;
  }

  auto encrypted =
      cryptographer_->Encrypt(SyncVaultObjectRole::kLocalState, record);
  if (!encrypted.has_value()) {
    failed_ = true;
    return;
  }

  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE,
      "INSERT OR REPLACE INTO entities(id, version, visit_time, record) "
      "VALUES (?, ?, ?, ?)"));
  statement.BindString(0, id);
  statement.BindInt64(1, version);
  if (visit_time) {
    statement.BindInt64(
        2, visit_time->ToDeltaSinceWindowsEpoch().InMicroseconds());
  } else {
    statement.BindNull(2);
  }

  statement.BindBlob(3, std::move(*encrypted));
  failed_ |= !statement.Run();
}

void PagedEntityStore::Delete(const std::string& id) {
  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE, "DELETE FROM entities WHERE id = ?"));
  statement.BindString(0, id);
  failed_ |= !statement.Run();
}

std::optional<std::vector<uint8_t>> PagedEntityStore::Get(
    const std::string& id) {
  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE, "SELECT record FROM entities WHERE id = ?"));
  statement.BindString(0, id);
  if (!statement.Step()) {
    failed_ |= !statement.Succeeded();
    return std::nullopt;
  }

  return Decrypt(statement.ColumnBlob(0));
}

size_t PagedEntityStore::Count() {
  sql::Statement statement(
      db_->GetCachedStatement(SQL_FROM_HERE, "SELECT COUNT(*) FROM entities"));
  if (!statement.Step()) {
    failed_ = true;
    return 0;
  }

  return base::checked_cast<size_t>(statement.ColumnInt64(0));
}

void PagedEntityStore::ForEachNewerThan(int64_t version,
                                        size_t limit,
                                        RecordVisitor visitor) {
  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE,
      "SELECT id, record FROM entities WHERE version > ? ORDER BY version "
      "LIMIT ?"));
  statement.BindInt64(0, version);
  statement.BindInt64(1, base::checked_cast<int64_t>(limit));
  Visit(statement, visitor);
}

void PagedEntityStore::ForEach(RecordVisitor visitor) {
  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE, "SELECT id, record FROM entities"));
  Visit(statement, visitor);
}

void PagedEntityStore::Visit(sql::Statement& statement, RecordVisitor visitor) {
  while (statement.Step()) {
    std::optional<std::vector<uint8_t>> record =
        Decrypt(statement.ColumnBlob(1));
    if (!record || !visitor(statement.ColumnString(0), std::move(*record))) {
      return;
    }
  }

  failed_ |= !statement.Succeeded();
}

std::vector<std::string> PagedEntityStore::DeleteVisitsBefore(
    base::Time cutoff) {
  sql::Statement statement(db_->GetCachedStatement(
      SQL_FROM_HERE, "DELETE FROM entities WHERE visit_time < ? RETURNING id"));
  statement.BindInt64(0, cutoff.ToDeltaSinceWindowsEpoch().InMicroseconds());

  std::vector<std::string> ids;
  while (statement.Step()) {
    ids.push_back(statement.ColumnString(0));
  }

  failed_ |= !statement.Succeeded();
  return ids;
}

std::optional<std::vector<uint8_t>> PagedEntityStore::Decrypt(
    base::span<const uint8_t> data) {
  auto record = cryptographer_->Decrypt(SyncVaultObjectRole::kLocalState, data);
  if (!record.has_value()) {
    failed_ = true;
    return std::nullopt;
  }

  return std::move(*record);
}

}  // namespace syncer
