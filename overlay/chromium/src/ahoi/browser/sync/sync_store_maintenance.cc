// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/sync_store.h"
#include "sql/statement.h"
#include "sql/transaction.h"

namespace ahoi::sync {
namespace {

void BindVersion(sql::Statement& statement,
                 int offset,
                 const SyncVersion& version) {
  statement.BindInt(offset, version.model_version);
  statement.BindInt64(offset + 1, version.stamp.physical_time_us);
  statement.BindInt(offset + 2, static_cast<int>(version.stamp.logical));
  statement.BindString(offset + 3, version.stamp.device_tiebreak);
}

SyncVersion ReadVersion(sql::Statement& statement, int offset) {
  return {.model_version = statement.ColumnInt(offset),
          .stamp = {
              .physical_time_us = statement.ColumnInt64(offset + 1),
              .logical = static_cast<uint32_t>(statement.ColumnInt(offset + 2)),
              .device_tiebreak = statement.ColumnString(offset + 3)}};
}

int64_t ToMicros(base::Time value) {
  return value.ToDeltaSinceWindowsEpoch().InMicroseconds();
}

}  // namespace

bool SyncStore::WriteQuarantine(const SyncChange& change,
                                const std::string& reason) {
  sql::Statement statement(db_.GetUniqueStatement(
      "INSERT INTO sync_quarantine(mutation_id,entity_type,entity_id,reason,"
      "payload,received_at) VALUES(?,?,?,?,?,?)"));
  statement.BindString(0, change.mutation_id);
  statement.BindInt(1, static_cast<int>(change.entity_type));
  statement.BindString(2, change.entity_id.AsLowercaseString());
  statement.BindString(3, reason);
  // Quarantine never reaches logs or UI. It is profile-local diagnostic state
  // and has the same at-rest trust boundary as the canonical SQLite payload.
  statement.BindString(4, change.payload);
  statement.BindInt64(5, ToMicros(base::Time::Now()));
  return statement.Run();
}

SyncStore::Result SyncStore::ReadDeletionWatermark(EntityType type,
                                                   const base::Uuid& id,
                                                   SyncVersion* version) const {
  if (!version || !id.is_valid()) {
    return Result::kInvalidArgument;
  }
  sql::Statement statement(db_.GetUniqueStatement(
      "SELECT version_model,version_physical,version_logical,version_device "
      "FROM sync_deletion_watermarks WHERE entity_type=? AND entity_id=?"));
  statement.BindInt(0, static_cast<int>(type));
  statement.BindString(1, id.AsLowercaseString());
  if (!statement.Step()) {
    return statement.Succeeded() ? Result::kNotFound : Result::kDatabaseError;
  }
  *version = ReadVersion(statement, 0);
  return Result::kOk;
}

int64_t SyncStore::QuarantineCount() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsReady()) {
    return -1;
  }
  sql::Statement statement(
      db_.GetUniqueStatement("SELECT COUNT(*) FROM sync_quarantine"));
  return statement.Step() ? statement.ColumnInt64(0) : -1;
}

SyncStore::Result SyncStore::ReadCompactedWorkspaceMergeTargets(
    std::map<base::Uuid, base::Uuid>* targets) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsReady()) {
    return Result::kNotInitialized;
  }
  if (!targets) {
    return Result::kInvalidArgument;
  }
  sql::Statement query(db_.GetUniqueStatement(
      "SELECT m.source_id,m.target_id FROM sync_workspace_merge_watermarks m "
      "JOIN sync_deletion_watermarks w ON w.entity_id=m.source_id "
      "WHERE w.entity_type=?"));
  query.BindInt(0, static_cast<int>(EntityType::kWorkspace));
  std::map<base::Uuid, base::Uuid> result;
  while (query.Step()) {
    const base::Uuid source = base::Uuid::ParseLowercase(query.ColumnString(0));
    const base::Uuid target = base::Uuid::ParseLowercase(query.ColumnString(1));
    if (!source.is_valid() || !target.is_valid() || source == target) {
      return Result::kDatabaseError;
    }
    result.emplace(source, target);
  }
  if (!query.Succeeded()) {
    return Result::kDatabaseError;
  }
  *targets = std::move(result);
  return Result::kOk;
}

SyncStore::Result SyncStore::CompactExpiredTombstones(
    base::Time now,
    base::TimeDelta retention) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsReady()) {
    return Result::kNotInitialized;
  }
  if (now.is_null() || retention < base::TimeDelta()) {
    return Result::kInvalidArgument;
  }

  struct Candidate {
    EntityType type;
    std::string id;
    SyncVersion version;
  };
  std::vector<Candidate> candidates;
  sql::Statement select(db_.GetUniqueStatement(
      "SELECT t.entity_type,t.entity_id,t.version_model,t.version_physical,"
      "t.version_logical,t.version_device FROM sync_tombstones t WHERE "
      "t.deleted_at<=? AND NOT EXISTS(SELECT 1 FROM sync_outbox o WHERE "
      "o.entity_type=t.entity_type AND o.entity_id=t.entity_id)"));
  select.BindInt64(0, ToMicros(now - retention));
  while (select.Step()) {
    candidates.push_back({.type = static_cast<EntityType>(select.ColumnInt(0)),
                          .id = select.ColumnString(1),
                          .version = ReadVersion(select, 2)});
  }
  if (!select.Succeeded()) {
    return Result::kDatabaseError;
  }
  if (candidates.empty()) {
    return Result::kOk;
  }

  sql::Transaction transaction(&db_);
  if (!transaction.Begin()) {
    return Result::kDatabaseError;
  }
  for (const Candidate& candidate : candidates) {
    if (candidate.type == EntityType::kWorkspace) {
      SyncRecord record;
      if (GetRecord(candidate.type, base::Uuid::ParseLowercase(candidate.id),
                    &record) != Result::kOk) {
        return Result::kDatabaseError;
      }
      const auto* workspace = std::get_if<WorkspaceRecord>(&record);
      if (!workspace || !workspace->tombstone ||
          workspace->version != candidate.version) {
        return Result::kDatabaseError;
      }
      if (workspace->merged_into) {
        sql::Statement route(db_.GetUniqueStatement(
            "INSERT OR REPLACE INTO sync_workspace_merge_watermarks("
            "source_id,target_id) VALUES(?,?)"));
        route.BindString(0, candidate.id);
        route.BindString(1, workspace->merged_into->AsLowercaseString());
        if (!route.Run()) {
          return Result::kDatabaseError;
        }
      } else {
        sql::Statement clear_route(db_.GetUniqueStatement(
            "DELETE FROM sync_workspace_merge_watermarks WHERE source_id=?"));
        clear_route.BindString(0, candidate.id);
        if (!clear_route.Run()) {
          return Result::kDatabaseError;
        }
      }
    }
    sql::Statement watermark(db_.GetUniqueStatement(
        "INSERT OR REPLACE INTO sync_deletion_watermarks(entity_type,entity_id,"
        "version_model,version_physical,version_logical,version_device,"
        "compacted_at) VALUES(?,?,?,?,?,?,?)"));
    watermark.BindInt(0, static_cast<int>(candidate.type));
    watermark.BindString(1, candidate.id);
    BindVersion(watermark, 2, candidate.version);
    watermark.BindInt64(6, ToMicros(now));
    if (!watermark.Run()) {
      return Result::kDatabaseError;
    }

    ForgetDecodedRecords(candidate.type);
    sql::Statement remove_record(db_.GetUniqueStatement(
        "DELETE FROM sync_records WHERE entity_type=? AND entity_id=?"));
    remove_record.BindInt(0, static_cast<int>(candidate.type));
    remove_record.BindString(1, candidate.id);
    sql::Statement remove_tombstone(db_.GetUniqueStatement(
        "DELETE FROM sync_tombstones WHERE entity_type=? AND entity_id=?"));
    remove_tombstone.BindInt(0, static_cast<int>(candidate.type));
    remove_tombstone.BindString(1, candidate.id);
    if (!remove_record.Run() || !remove_tombstone.Run()) {
      return Result::kDatabaseError;
    }
  }
  if (!transaction.Commit()) {
    return Result::kDatabaseError;
  }
  NotifyChanged();
  return Result::kOk;
}

bool SyncStore::Checkpoint() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsReady() || in_memory_) {
    return true;
  }
  return db_.CheckpointDatabase(/*truncate=*/true);
}

bool SyncStore::PruneNativeTreeJournalInTransaction(
    std::string_view protected_receipt_id,
    size_t max_receipts,
    size_t max_observations) {
  const std::string protected_id(protected_receipt_id);
  sql::Statement prune_observations(db_.GetUniqueStatement(
      "DELETE FROM sync_native_tree_observations "
      "WHERE (?='' OR receipt_id<>?) AND rowid NOT IN ("
      "SELECT rowid FROM sync_native_tree_observations "
      "ORDER BY rowid DESC LIMIT ?)"));
  prune_observations.BindString(0, protected_id);
  prune_observations.BindString(1, protected_id);
  prune_observations.BindInt64(2, static_cast<int64_t>(max_observations));
  if (!prune_observations.Run()) {
    return false;
  }

  // Always retain receipts still referenced by a retained observation as well
  // as the active baseline receipt and newest planned receipts, so cancelled
  // projections can never evict the native store's current baseline.
  sql::Statement prune_receipts(db_.GetUniqueStatement(
      "DELETE FROM sync_native_tree_receipts "
      "WHERE (?='' OR receipt_id<>?) "
      "AND receipt_id NOT IN ("
      "SELECT receipt_id FROM sync_native_tree_observations) "
      "AND rowid NOT IN ("
      "SELECT rowid FROM sync_native_tree_receipts "
      "ORDER BY rowid DESC LIMIT ?)"));
  prune_receipts.BindString(0, protected_id);
  prune_receipts.BindString(1, protected_id);
  prune_receipts.BindInt64(2, static_cast<int64_t>(max_receipts));
  return prune_receipts.Run();
}

void SyncStore::ReclaimFreeSpaceIfNeeded() {
  if (!IsReady() || in_memory_) {
    return;
  }
  int auto_vacuum = 0;
  {
    sql::Statement query(db_.GetUniqueStatement("PRAGMA auto_vacuum"));
    if (query.Step()) {
      auto_vacuum = query.ColumnInt(0);
    }
  }
  int64_t freelist_count = 0;
  {
    sql::Statement query(db_.GetUniqueStatement("PRAGMA freelist_count"));
    if (query.Step()) {
      freelist_count = query.ColumnInt64(0);
    }
  }
  int64_t page_count = 0;
  {
    sql::Statement query(db_.GetUniqueStatement("PRAGMA page_count"));
    if (query.Step()) {
      page_count = query.ColumnInt64(0);
    }
  }
  // 2 = INCREMENTAL. Activating incremental auto_vacuum on an existing
  // auto_vacuum=NONE database requires a one-time VACUUM; run it on fresh tiny
  // databases or when >= 1 MiB (256 x 4 KiB pages) is reclaimable.
  constexpr int kAutoVacuumIncremental = 2;
  constexpr int64_t kVacuumFreelistThresholdPages = 256;
  constexpr int64_t kFreshDatabaseMaxPages = 32;
  constexpr int64_t kIncrementalVacuumFreelistThresholdPages = 64;
  if (auto_vacuum != kAutoVacuumIncremental &&
      (freelist_count >= kVacuumFreelistThresholdPages ||
       page_count <= kFreshDatabaseMaxPages)) {
    if (db_.Execute("PRAGMA auto_vacuum=2")) {
      std::ignore = db_.Vacuum();
    }
  } else if (auto_vacuum == kAutoVacuumIncremental &&
             freelist_count >= kIncrementalVacuumFreelistThresholdPages) {
    std::ignore = db_.Execute("PRAGMA incremental_vacuum(512)");
  }
  std::ignore = db_.CheckpointDatabase(/*truncate=*/true);
}

SyncStore::Result SyncStore::PruneMaintenanceData(size_t max_receipts,
                                                  size_t max_observations,
                                                  size_t max_inbox_rows,
                                                  bool reclaim_disk_space) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsReady()) {
    return Result::kNotInitialized;
  }
  {
    sql::Transaction transaction(&db_);
    if (!transaction.Begin()) {
      return Result::kDatabaseError;
    }
    if (!PruneNativeTreeJournalInTransaction({}, max_receipts,
                                             max_observations)) {
      return Result::kDatabaseError;
    }
    // Prune only consumed sync_inbox rows beyond the recent deduplication
    // window that are already reflected in sync_records or
    // sync_deletion_watermarks at an equal or newer version. Never touch
    // unprocessed inbox rows, sync_outbox, sync_quarantine, sync_records, or
    // sync_tombstones.
    sql::Statement prune_inbox(db_.GetUniqueStatement(
        "DELETE FROM sync_inbox "
        "WHERE rowid NOT IN ("
        "SELECT rowid FROM sync_inbox ORDER BY received_at DESC, rowid DESC "
        "LIMIT ?) "
        "AND ("
        "EXISTS (SELECT 1 FROM sync_records r "
        "WHERE r.entity_type=sync_inbox.entity_type "
        "AND r.entity_id=sync_inbox.entity_id "
        "AND (r.model_version,r.version_physical,r.version_logical,"
        "r.version_device)>=(sync_inbox.version_model,"
        "sync_inbox.version_physical,sync_inbox.version_logical,"
        "sync_inbox.version_device)) "
        "OR EXISTS (SELECT 1 FROM sync_deletion_watermarks w "
        "WHERE w.entity_type=sync_inbox.entity_type "
        "AND w.entity_id=sync_inbox.entity_id "
        "AND (w.version_model,w.version_physical,w.version_logical,"
        "w.version_device)>=(sync_inbox.version_model,"
        "sync_inbox.version_physical,sync_inbox.version_logical,"
        "sync_inbox.version_device)))"));
    prune_inbox.BindInt64(0, static_cast<int64_t>(max_inbox_rows));
    if (!prune_inbox.Run() || !transaction.Commit()) {
      return Result::kDatabaseError;
    }
  }
  if (reclaim_disk_space && !in_memory_) {
    ReclaimFreeSpaceIfNeeded();
  }
  return Result::kOk;
}

}  // namespace ahoi::sync
