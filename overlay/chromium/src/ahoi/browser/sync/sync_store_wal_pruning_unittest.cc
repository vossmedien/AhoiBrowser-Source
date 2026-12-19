// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/hybrid_logical_clock.h"
#include "ahoi/browser/sync/native_tree_sync_journal.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_model.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/browser/sync/sync_store.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/cstring_view.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

using Result = SyncStore::Result;

base::Uuid Id(unsigned value) {
  return base::Uuid::ParseLowercase(
      base::StringPrintf("c1000000-0000-4000-8000-%012x", value));
}

base::Time At(int64_t seconds = 10) {
  return base::Time::UnixEpoch() + base::Seconds(seconds);
}

SyncVersion Version(unsigned device_num, int64_t physical_offset) {
  return {.stamp = {.physical_time_us =
                        kMinimumSyncClockPhysicalUs + physical_offset * 1000000,
                    .device_tiebreak = Id(device_num).AsLowercaseString()}};
}

SyncAuthorization Approved() {
  return base::BindRepeating([] { return true; });
}

WorkspaceRecord MakeWorkspace(unsigned id,
                              std::string name,
                              SyncVersion version,
                              bool tombstone = false) {
  WorkspaceRecord record{.id = Id(id),
                         .name = std::move(name),
                         .sort_key = base::StringPrintf("k%04u", id),
                         .created_at = At(),
                         .modified_at = At(),
                         .tombstone = tombstone,
                         .version = std::move(version)};
  SyncRecord wrapped = record;
  EXPECT_TRUE(StampLocalMutation(/*existing=*/nullptr, &wrapped));
  return std::get<WorkspaceRecord>(wrapped);
}

SyncChange MakeRemoteChange(const SyncRecord& record, std::string mutation_id) {
  std::string payload;
  EXPECT_TRUE(SerializeRecord(record, &payload));
  return {.mutation_id = std::move(mutation_id),
          .entity_type = GetEntityType(record),
          .entity_id = GetEntityId(record),
          .kind = IsTombstone(record) ? ChangeKind::kDelete : ChangeKind::kUpsert,
          .version = GetVersion(record),
          .payload = std::move(payload)};
}

}  // namespace

class SyncStoreWalPruningTest : public testing::Test {
 protected:
  std::string QueryPragmaString(SyncStore& store, base::cstring_view sql_text) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    sql::Statement stmt(store.db_.GetUniqueStatement(sql_text));
    return stmt.Step() ? stmt.ColumnString(0) : std::string();
  }

  int QueryPragmaInt(SyncStore& store, base::cstring_view sql_text) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    sql::Statement stmt(store.db_.GetUniqueStatement(sql_text));
    return stmt.Step() ? stmt.ColumnInt(0) : -1;
  }

  int64_t CountRows(SyncStore& store, const char* table) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    const std::string sql = std::string("SELECT COUNT(*) FROM ") + table;
    sql::Statement stmt(store.db_.GetUniqueStatement(sql));
    return stmt.Step() ? stmt.ColumnInt64(0) : -1;
  }

  bool HasReceipt(SyncStore& store, const std::string& receipt_id) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    sql::Statement stmt(store.db_.GetUniqueStatement(
        "SELECT 1 FROM sync_native_tree_receipts WHERE receipt_id=?"));
    stmt.BindString(0, receipt_id);
    return stmt.Step();
  }

  bool HasInboxMutation(SyncStore& store, const std::string& mutation_id) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    sql::Statement stmt(store.db_.GetUniqueStatement(
        "SELECT 1 FROM sync_inbox WHERE mutation_id=?"));
    stmt.BindString(0, mutation_id);
    return stmt.Step();
  }

  bool InsertRawInboxRow(SyncStore& store,
                         const SyncChange& change,
                         int64_t received_at_us) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    sql::Statement stmt(store.db_.GetUniqueStatement(
        "INSERT INTO sync_inbox(mutation_id,entity_type,entity_id,change_kind,"
        "payload,version_model,version_physical,version_logical,version_device,"
        "received_at) VALUES(?,?,?,?,?,?,?,?,?,?)"));
    stmt.BindString(0, change.mutation_id);
    stmt.BindInt(1, static_cast<int>(change.entity_type));
    stmt.BindString(2, change.entity_id.AsLowercaseString());
    stmt.BindInt(3, static_cast<int>(change.kind));
    stmt.BindString(4, change.payload);
    stmt.BindInt(5, change.version.model_version);
    stmt.BindInt64(6, change.version.stamp.physical_time_us);
    stmt.BindInt64(7, change.version.stamp.logical);
    stmt.BindString(8, change.version.stamp.device_tiebreak);
    stmt.BindInt64(9, received_at_us);
    return stmt.Run();
  }

  bool ExecuteRaw(SyncStore& store, base::cstring_view sql_text) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    return store.db_.Execute(sql_text);
  }

  bool VacuumRaw(SyncStore& store) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    return store.db_.Vacuum();
  }

  bool InsertBlobRow(SyncStore& store,
                     const char* table,
                     const std::string& receipt_id,
                     const std::string& payload) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store.sequence_checker_);
    const std::string sql =
        std::string("INSERT INTO ") + table + "(receipt_id,payload) VALUES(?,?)";
    sql::Statement stmt(store.db_.GetUniqueStatement(sql));
    stmt.BindString(0, receipt_id);
    stmt.BindString(1, payload);
    return stmt.Run();
  }
};

TEST_F(SyncStoreWalPruningTest,
       OnDiskStoreUsesWalModeWithoutFullFsyncAndCheckpointsCleanly) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const base::FilePath path = directory.GetPath().AppendASCII("sync.sqlite");

  const WorkspaceRecord ws = MakeWorkspace(10, "Main", Version(1, 1));
  {
    SyncStore store;
    ASSERT_TRUE(store.Initialize(path));
    EXPECT_EQ("wal", QueryPragmaString(store, "PRAGMA journal_mode"));
    EXPECT_EQ(0, QueryPragmaInt(store, "PRAGMA fullfsync"));
    // Chromium sql::Database configures PRAGMA synchronous = NORMAL (1) for WAL.
    EXPECT_EQ(1, QueryPragmaInt(store, "PRAGMA synchronous"));

    ASSERT_EQ(Result::kOk, store.PutLocalRecord(ws));
    EXPECT_TRUE(store.Checkpoint());
    const base::FilePath wal_path = sql::Database::WriteAheadLogPath(path);
    if (base::PathExists(wal_path)) {
      EXPECT_EQ(0, base::GetFileSize(wal_path).value_or(-1));
    }
  }

  EXPECT_FALSE(base::PathExists(sql::Database::WriteAheadLogPath(path)));
  SyncStore reopened;
  ASSERT_TRUE(reopened.Initialize(path));
  SyncRecord loaded;
  ASSERT_EQ(Result::kOk, reopened.GetRecord(EntityType::kWorkspace, ws.id, &loaded));
  EXPECT_EQ("Main", std::get<WorkspaceRecord>(loaded).name);
}

TEST_F(SyncStoreWalPruningTest,
       NativeTreeJournalBoundsReceiptsAndObservationsWhileProtectingActiveBaseline) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  HybridLogicalClock clock(Id(1).AsLowercaseString());
  NativeTreeSyncJournal journal(&store);

  NativeTreeSyncSnapshot native;
  native.tree.workspaces.push_back({.id = Id(20),
                                    .name = u"Work",
                                    .sort_key = "0",
                                    .created_at = At(),
                                    .modified_at = At()});
  const auto active_receipt = journal.PlanProjection(native.tree, Approved());
  ASSERT_TRUE(active_receipt.has_value());
  native.baseline_receipt = *active_receipt;
  bool wrote = false;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));

  // Simulate 10 consecutive cancelled/unused projections after the active one.
  for (int i = 0; i < 10; ++i) {
    ASSERT_TRUE(journal.PlanProjection(native.tree, Approved()).has_value());
  }
  EXPECT_LE(CountRows(store, "sync_native_tree_observations"),
            static_cast<int64_t>(SyncStore::kDefaultRetainedNativeTreeObservations));
  EXPECT_LE(CountRows(store, "sync_native_tree_receipts"),
            static_cast<int64_t>(SyncStore::kDefaultRetainedNativeTreeReceipts + 1));
  // Active baseline receipt referenced by observation must NEVER be evicted.
  EXPECT_TRUE(HasReceipt(store, *active_receipt));

  // Subsequent reconciliations across 10 distinct receipts keep both tables bounded.
  for (int i = 0; i < 10; ++i) {
    native.tree.workspaces.front().name =
        u"Work " + base::UTF8ToUTF16(base::StringPrintf("%d", i));
    native.tree.workspaces.front().modified_at = At(20 + i);
    const auto next_receipt = journal.PlanProjection(native.tree, Approved());
    ASSERT_TRUE(next_receipt.has_value());
    native.baseline_receipt = *next_receipt;
    ASSERT_TRUE(
        journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  }
  EXPECT_LE(CountRows(store, "sync_native_tree_observations"),
            static_cast<int64_t>(SyncStore::kDefaultRetainedNativeTreeObservations));
  EXPECT_LE(CountRows(store, "sync_native_tree_receipts"),
            static_cast<int64_t>(SyncStore::kDefaultRetainedNativeTreeReceipts));
}

TEST_F(SyncStoreWalPruningTest,
       PruneMaintenanceDataRemovesOnlyConsumedInboxAndPreservesLiveData) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());

  // 1. Active local record + pending outbox row.
  const WorkspaceRecord local_ws = MakeWorkspace(30, "Local", Version(1, 10));
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(local_ws, "local-outbox-mut"));
  ASSERT_EQ(1, store.PendingOutboxCount());

  // 2. Live tombstone that must not be touched by inbox pruning.
  const WorkspaceRecord tombstoned_ws =
      MakeWorkspace(31, "Removed", Version(2, 11), /*tombstone=*/true);
  ASSERT_EQ(Result::kOk,
            store.ApplyRemoteBatch(
                {.changes = {MakeRemoteChange(tombstoned_ws, "remote-tombstone")},
                 .next_change_token = "tok-tomb"}));

  // 3. Quarantined malformed remote change that must stay intact.
  const SyncChange invalid_change{.mutation_id = "bad-envelope",
                                  .entity_type = EntityType::kWorkspace,
                                  .entity_id = Id(32),
                                  .kind = ChangeKind::kUpsert,
                                  .version = Version(2, 12),
                                  .payload = "{not-valid-json"};
  ASSERT_EQ(Result::kOk, store.ApplyRemoteBatch({.changes = {invalid_change},
                                                 .next_change_token = "tok-q"}));
  ASSERT_EQ(1, store.QuarantineCount());

  // 4. Two unreflected/unprocessed inbox rows with OLD timestamps (outside LIMIT 3):
  //    (a) entity does not exist in sync_records or sync_deletion_watermarks;
  //    (b) entity exists in sync_records at an OLDER version than the inbox row.
  const WorkspaceRecord missing_ws = MakeWorkspace(40, "Unapplied", Version(2, 1));
  const SyncChange unapplied_missing =
      MakeRemoteChange(missing_ws, "inbox-unapplied-missing");
  ASSERT_TRUE(InsertRawInboxRow(store, unapplied_missing, /*received_at_us=*/10));

  const WorkspaceRecord applied_old = MakeWorkspace(41, "V1", Version(2, 5));
  ASSERT_EQ(Result::kOk,
            store.ApplyRemoteBatch(
                {.changes = {MakeRemoteChange(applied_old, "inbox-v1")},
                 .next_change_token = "tok-v1"}));
  const WorkspaceRecord newer_unapplied = MakeWorkspace(41, "V2", Version(2, 99));
  const SyncChange unapplied_newer =
      MakeRemoteChange(newer_unapplied, "inbox-unapplied-newer");
  ASSERT_TRUE(InsertRawInboxRow(store, unapplied_newer, /*received_at_us=*/20));

  // 5. Ten consumed remote updates for active entities (all reflected in sync_records).
  for (unsigned i = 0; i < 10; ++i) {
    const WorkspaceRecord ws =
        MakeWorkspace(100 + i, base::StringPrintf("WS-%u", i), Version(2, 20 + i));
    ASSERT_EQ(Result::kOk,
              store.ApplyRemoteBatch(
                  {.changes = {MakeRemoteChange(ws, base::StringPrintf("consumed-%u", i))},
                   .next_change_token = base::StringPrintf("tok-%u", i)}));
  }
  const int64_t inbox_before = store.InboxCount();
  EXPECT_EQ(14, inbox_before);

  ASSERT_EQ(Result::kOk,
            store.PruneMaintenanceData(/*max_receipts=*/3,
                                       /*max_observations=*/3,
                                       /*max_inbox_rows=*/3,
                                       /*reclaim_disk_space=*/false));

  // Keeps the 3 newest inbox rows PLUS both unreflected/unprocessed rows = 5.
  EXPECT_EQ(5, store.InboxCount());
  EXPECT_TRUE(HasInboxMutation(store, "inbox-unapplied-missing"));
  EXPECT_TRUE(HasInboxMutation(store, "inbox-unapplied-newer"));
  EXPECT_FALSE(HasInboxMutation(store, "consumed-0"));
  EXPECT_TRUE(HasInboxMutation(store, "consumed-9"));

  // Outbox, quarantine, active records and tombstones are untouched.
  EXPECT_EQ(1, store.PendingOutboxCount());
  EXPECT_EQ(1, store.QuarantineCount());
  EXPECT_EQ(1, CountRows(store, "sync_tombstones"));
  SyncRecord check_local;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kWorkspace, local_ws.id, &check_local));
  EXPECT_EQ("Local", std::get<WorkspaceRecord>(check_local).name);
  SyncRecord check_tombstone;
  ASSERT_EQ(Result::kOk, store.GetRecord(EntityType::kWorkspace,
                                         tombstoned_ws.id, &check_tombstone));
  EXPECT_TRUE(IsTombstone(check_tombstone));
  for (unsigned i = 0; i < 10; ++i) {
    SyncRecord active;
    ASSERT_EQ(Result::kOk,
              store.GetRecord(EntityType::kWorkspace, Id(100 + i), &active));
    EXPECT_FALSE(IsTombstone(active));
  }
}

TEST_F(SyncStoreWalPruningTest,
       PruneMaintenanceDataShrinksBloatedDatabaseOnDiskAndEnablesIncrementalVacuum) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const base::FilePath path = directory.GetPath().AppendASCII("bloated.sqlite");
  const WorkspaceRecord active_ws = MakeWorkspace(70, "KeepMe", Version(1, 5));

  {
    SyncStore store;
    ASSERT_TRUE(store.Initialize(path));
    ASSERT_EQ(Result::kOk, store.PutLocalRecord(active_ws));
    // Simulate a legacy pre-WAL auto_vacuum=NONE database with 20x128 KiB blobs.
    ASSERT_TRUE(ExecuteRaw(store, "PRAGMA auto_vacuum=0"));
    ASSERT_TRUE(VacuumRaw(store));
    const std::string blob(128 * 1024, 'B');
    for (int i = 0; i < 20; ++i) {
      ASSERT_TRUE(InsertBlobRow(store, "sync_native_tree_receipts",
                                base::StringPrintf("r-%02d", i), blob));
      ASSERT_TRUE(InsertBlobRow(store, "sync_native_tree_observations",
                                base::StringPrintf("o-%02d", i), blob));
    }
    ASSERT_TRUE(store.Checkpoint());

    const int64_t size_before = base::GetFileSize(path).value_or(0);
    ASSERT_GT(size_before, 4 * 1024 * 1024);

    ASSERT_EQ(Result::kOk,
              store.PruneMaintenanceData(/*max_receipts=*/3,
                                         /*max_observations=*/3,
                                         /*max_inbox_rows=*/10,
                                         /*reclaim_disk_space=*/true));

    EXPECT_EQ(3, CountRows(store, "sync_native_tree_observations"));
    EXPECT_LE(CountRows(store, "sync_native_tree_receipts"), 6);
    EXPECT_EQ(2, QueryPragmaInt(store, "PRAGMA auto_vacuum"));
    const int64_t size_after = base::GetFileSize(path).value_or(0);
    EXPECT_LT(size_after, size_before / 2);
  }

  SyncStore reopened;
  ASSERT_TRUE(reopened.Initialize(path));
  SyncRecord loaded;
  ASSERT_EQ(Result::kOk,
            reopened.GetRecord(EntityType::kWorkspace, active_ws.id, &loaded));
  EXPECT_EQ("KeepMe", std::get<WorkspaceRecord>(loaded).name);
}

}  // namespace ahoi::sync
