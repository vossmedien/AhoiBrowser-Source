// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/sync/hybrid_logical_clock.h"
#include "ahoi/browser/sync/native_tree_sync_journal.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_store.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/stringprintf.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/test/scoped_error_expecter.h"
#include "sql/test/test_helpers.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

using Result = SyncStore::Result;

base::Uuid Id(unsigned value) {
  return base::Uuid::ParseLowercase(
      base::StringPrintf("b0000000-0000-4000-8000-%012x", value));
}

base::Time At() {
  return base::Time::UnixEpoch() + base::Seconds(1);
}

SyncVersion Version() {
  return {.stamp = {.physical_time_us = kMinimumSyncClockPhysicalUs + 1000000,
                    .device_tiebreak = Id(1).AsLowercaseString()}};
}

std::vector<SyncRecord> CaptureRows() {
  const DeviceRecord device{.id = Id(1),
                            .type = DeviceType::kMacDesktop,
                            .display_name = "Fixture Mac",
                            .created_at = At(),
                            .last_seen = At(),
                            .version = Version()};
  const WorkspaceRecord workspace{.id = Id(2),
                                  .name = "Fixture workspace",
                                  .sort_key = "0",
                                  .created_at = At(),
                                  .modified_at = At(),
                                  .version = Version()};
  const TreeNodeRecord page{.id = Id(3),
                            .workspace_id = Id(2),
                            .kind = TreeNodeKind::kPage,
                            .title = "Shared temporary page",
                            .url = "https://example.test/shared",
                            .sort_key = "0",
                            .created_at = At(),
                            .modified_at = At(),
                            .version = Version(),
                            .is_temporary = true,
                            .target_kind = SharedTabTargetKind::kWeb};
  const RemoteTabRecord presence{.id = Id(4),
                                 .device_id = Id(1),
                                 .session_id = Id(5),
                                 .workspace_id = Id(2),
                                 .url = page.url,
                                 .title = page.title,
                                 .opened_at = At(),
                                 .last_active = At(),
                                 .version = Version(),
                                 .tree_node_id = page.id,
                                 .target_kind = page.target_kind};
  // Presence first deliberately tests post-batch, rather than append-order,
  // reference validation. The caller does not need a second transaction.
  return {presence, page, workspace, device};
}

SyncAuthorization Approved() {
  return base::BindRepeating([] { return true; });
}

class StoreObserver : public SyncStoreObserver {
 public:
  void OnSyncStoreChanged() override { ++notifications; }
  int notifications = 0;
};

TEST(UnifiedSyncStoreTest, CompleteCaptureIsOneCommitAndOneNotification) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  StoreObserver observer;
  store.AddObserver(&observer);
  EXPECT_EQ(Result::kOk, store.PutLocalBatch(CaptureRows(), Approved()));
  EXPECT_EQ(1, observer.notifications);
  EXPECT_EQ(4, store.PendingOutboxCount());
  SyncRecord page;
  ASSERT_EQ(Result::kOk, store.GetRecord(EntityType::kTreeNode, Id(3), &page));
  EXPECT_TRUE(std::get<TreeNodeRecord>(page).is_temporary);
  EXPECT_TRUE(HasCompleteFieldVersions(page));
  store.RemoveObserver(&observer);
}

TEST(UnifiedSyncStoreTest, RevocationAtFinalBoundaryRollsBackEveryRow) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  auto checks = std::make_shared<int>(0);
  auto authorization = base::BindRepeating(
      [](std::shared_ptr<int> count) { return ++*count == 1; }, checks);
  EXPECT_EQ(Result::kNotAuthorized,
            store.PutLocalBatch(CaptureRows(), authorization));
  EXPECT_EQ(2, *checks);
  EXPECT_EQ(0, store.PendingOutboxCount());
  SyncRecord row;
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kTreeNode, Id(3), &row));
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kRemoteTab, Id(4), &row));
  EXPECT_EQ(Result::kOk, store.PutLocalBatch(CaptureRows(), Approved()));
}

TEST(UnifiedSyncStoreTest, MissingPageNeverCommitsAnUnlinkedLocalPresence) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const auto rows = CaptureRows();
  EXPECT_EQ(Result::kInvalidArgument,
            store.PutLocalBatch({rows.front()}, Approved()));
  EXPECT_EQ(0, store.PendingOutboxCount());
  SyncRecord row;
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kRemoteTab, Id(4), &row));
}

TEST(UnifiedSyncStoreTest, LateSqlFailureRollsBackEarlierRowsAndOutbox) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto path = directory.GetPath().AppendASCII("format3.sqlite");
  {
    // The store holds SQLite's exclusive lock while open, so the fixture
    // constraint is installed between a schema-creating and the tested
    // session.
    SyncStore schema_store;
    ASSERT_TRUE(schema_store.Initialize(path));
  }
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path));
    // Chromium's sql::Database keeps triggers disabled, so the late failure
    // is an equivalent (still empty) sync_records table whose CHECK rejects
    // the Device row, written last. REPLACE resolves a CHECK like ABORT.
    ASSERT_TRUE(database.Execute("DROP TABLE sync_records"));
    ASSERT_TRUE(database.Execute(
        "CREATE TABLE sync_records("
        "entity_type INTEGER NOT NULL CHECK(entity_type BETWEEN 0 AND 14),"
        "entity_id TEXT NOT NULL,payload TEXT NOT NULL,tombstone INTEGER "
        "NOT NULL CHECK(tombstone IN (0,1)),model_version INTEGER NOT NULL,"
        "version_physical INTEGER NOT NULL,version_logical INTEGER NOT NULL,"
        "version_device TEXT NOT NULL,PRIMARY KEY(entity_type,entity_id),"
        "CHECK(entity_type<>0))"));
  }
  SyncStore store;
  ASSERT_TRUE(store.Initialize(path));
  sql::test::ScopedErrorExpecter errors;
  errors.ExpectError(SQLITE_CONSTRAINT_CHECK);
  EXPECT_EQ(Result::kDatabaseError,
            store.PutLocalBatch(CaptureRows(), Approved()));
  EXPECT_TRUE(errors.SawExpectedErrors());
  EXPECT_EQ(0, store.PendingOutboxCount());
  SyncRecord row;
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kTreeNode, Id(3), &row));
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kRemoteTab, Id(4), &row));
}

TEST(UnifiedSyncStoreTest, OldDevelopmentStoreIsRefusedWithoutMigration) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto path = directory.GetPath().AppendASCII("old-development.sqlite");
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, 5, 5));
    ASSERT_TRUE(
        database.Execute("CREATE TABLE preserved(value TEXT NOT NULL)"));
    ASSERT_TRUE(database.Execute("INSERT INTO preserved VALUES('unchanged')"));
  }
  {
    SyncStore store;
    EXPECT_FALSE(store.Initialize(path));
  }
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, 5, 5));
    EXPECT_EQ(5, meta.GetVersionNumber());
    sql::Statement query(
        database.GetUniqueStatement("SELECT value FROM preserved"));
    ASSERT_TRUE(query.Step());
    EXPECT_EQ("unchanged", query.ColumnString(0));
  }
  SyncStore fresh;
  EXPECT_TRUE(fresh.Initialize(
      directory.GetPath().AppendASCII("fresh-format3.sqlite")));
  EXPECT_FALSE(fresh.incompatible_schema());
}

TEST(UnifiedSyncStoreTest, IncompatibleStoreIsRetainedUnchangedOnRequest) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto path = directory.GetPath().AppendASCII("sync-format3.sqlite");
  const auto state = directory.GetPath().AppendASCII("cksync-format3.state");
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, SyncStore::kCurrentSchemaVersion - 1,
                          SyncStore::kCurrentSchemaVersion - 1));
    ASSERT_TRUE(
        database.Execute("CREATE TABLE preserved(value TEXT NOT NULL)"));
    ASSERT_TRUE(database.Execute("INSERT INTO preserved VALUES('unchanged')"));
  }
  ASSERT_TRUE(base::WriteFile(state, "engine-state"));
  {
    SyncStore store;
    EXPECT_FALSE(store.Initialize(path));
    EXPECT_TRUE(store.incompatible_schema());
  }

  const base::Time now = base::Time::FromSecondsSinceUnixEpoch(1793000000);
  const std::optional<base::FilePath> folder =
      SyncStore::RetainIncompatibleStore(path, {state}, now);
  ASSERT_TRUE(folder.has_value());
  EXPECT_EQ(directory.GetPath().AppendASCII("Retained"), folder->DirName());
  EXPECT_FALSE(base::PathExists(path));
  EXPECT_FALSE(base::PathExists(state));
  std::string retained_state;
  ASSERT_TRUE(base::ReadFileToString(folder->Append(state.BaseName()),
                                     &retained_state));
  EXPECT_EQ("engine-state", retained_state);
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(folder->Append(path.BaseName())));
    sql::Statement query(
        database.GetUniqueStatement("SELECT value FROM preserved"));
    ASSERT_TRUE(query.Step());
    EXPECT_EQ("unchanged", query.ColumnString(0));
  }

  SyncStore fresh;
  EXPECT_TRUE(fresh.Initialize(path));
  EXPECT_FALSE(fresh.incompatible_schema());
}

TEST(UnifiedSyncStoreTest, NewerStoreIsKeptAndStaleSidecarsNeverRemain) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto path = directory.GetPath().AppendASCII("sync-format3.sqlite");
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, SyncStore::kCurrentSchemaVersion + 1,
                          SyncStore::kCurrentSchemaVersion + 1));
  }
  {
    SyncStore store;
    EXPECT_FALSE(store.Initialize(path));
    EXPECT_TRUE(store.incompatible_schema());
    EXPECT_TRUE(store.newer_schema());
  }
  const base::Time now = base::Time::FromSecondsSinceUnixEpoch(1793000000);
  EXPECT_FALSE(SyncStore::RetainIncompatibleStore(path, {}, now).has_value());
  EXPECT_TRUE(base::PathExists(path));

  const auto older = directory.GetPath().AppendASCII("older.sqlite");
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(older));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, SyncStore::kCurrentSchemaVersion - 1,
                          SyncStore::kCurrentSchemaVersion - 1));
  }
  // A stale sidecar without valid SQLite state is discarded by the probe's
  // open; nothing from the old store may remain beside a fresh one.
  ASSERT_TRUE(
      base::WriteFile(sql::Database::WriteAheadLogPath(older), "stale"));
  ASSERT_TRUE(SyncStore::RetainIncompatibleStore(older, {}, now).has_value());
  EXPECT_FALSE(base::PathExists(older));
  EXPECT_FALSE(base::PathExists(sql::Database::WriteAheadLogPath(older)));
  EXPECT_FALSE(base::PathExists(sql::Database::JournalPath(older)));
  SyncStore fresh;
  EXPECT_TRUE(fresh.Initialize(older));
}

TEST(UnifiedSyncStoreTest, CompatibleOrMissingStoreIsNeverRetained) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto path = directory.GetPath().AppendASCII("sync-format3.sqlite");
  const base::Time now = base::Time::FromSecondsSinceUnixEpoch(1793000000);
  EXPECT_FALSE(SyncStore::RetainIncompatibleStore(path, {}, now).has_value());
  {
    SyncStore store;
    ASSERT_TRUE(store.Initialize(path));
  }
  EXPECT_FALSE(SyncStore::RetainIncompatibleStore(path, {}, now).has_value());
  EXPECT_TRUE(base::PathExists(path));
  EXPECT_FALSE(base::PathExists(directory.GetPath().AppendASCII("Retained")));
}

TEST(UnifiedSyncStoreTest, TwoNodeCycleRollsBackTheWholeBatch) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  TreeNodeRecord first{.id = Id(10),
                       .workspace_id = Id(2),
                       .parent_id = Id(11),
                       .title = "First folder",
                       .sort_key = "A",
                       .created_at = At(),
                       .modified_at = At(),
                       .version = Version()};
  auto second = first;
  second.id = Id(11);
  second.parent_id = first.id;
  second.title = "Second folder";
  EXPECT_TRUE(ValidateRecord(first));
  EXPECT_TRUE(ValidateRecord(second));
  EXPECT_EQ(Result::kInvalidArgument,
            store.PutLocalBatch({first, second}, Approved()));
  EXPECT_EQ(0, store.PendingOutboxCount());
  SyncRecord row;
  EXPECT_EQ(Result::kNotFound,
            store.GetRecord(EntityType::kTreeNode, first.id, &row));
}

TEST(UnifiedSyncStoreTest,
     IdempotentPresenceReplayDoesNotReauthorizeOldTarget) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const auto rows = CaptureRows();
  ASSERT_EQ(Result::kOk, store.PutLocalBatch(rows, Approved()));
  auto page = std::get<TreeNodeRecord>(rows[1]);
  page.url = "https://example.test/new-target";
  page.version.stamp.logical = 1;
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(page));
  const auto before = store.PendingOutboxCount();
  EXPECT_EQ(Result::kAlreadyApplied, store.PutLocalRecord(rows.front()));
  EXPECT_EQ(before, store.PendingOutboxCount());
  SyncRecord stored;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, page.id, &stored));
  EXPECT_EQ(page.url, std::get<TreeNodeRecord>(stored).url);
}

TEST(UnifiedSyncStoreTest,
     NativeInboxBootstrapUsesBottomAndCannotUndoUserEdit) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  HybridLogicalClock clock(Id(1).AsLowercaseString());
  const auto original_clock = clock.last();
  NativeTreeSyncJournal journal(&store);
  NativeTreeSyncSnapshot native;
  const auto inbox_id =
      base::Uuid::ParseLowercase("83699047-edf8-580d-948d-9c37acc35cb6");
  native.tree.workspaces.push_back({.id = inbox_id,
                                    .name = u"Inbox",
                                    .sort_key = "0",
                                    .created_at = base::Time::UnixEpoch(),
                                    .modified_at = base::Time::UnixEpoch()});
  bool wrote = false;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  EXPECT_TRUE(wrote);
  EXPECT_EQ(original_clock, clock.last());
  SyncRecord bootstrap;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kWorkspace, inbox_id, &bootstrap));
  const HlcStamp bottom{
      .physical_time_us = kMinimumSyncClockPhysicalUs,
      .device_tiebreak = "9e20c6c4-c12a-52ed-b9c5-6e65b49a2d86"};
  EXPECT_EQ(bottom, GetVersion(bootstrap).stamp);
  ASSERT_TRUE(HasCompleteFieldVersions(bootstrap));
  for (const auto& [field, stamp] :
       std::get<WorkspaceRecord>(bootstrap).field_versions) {
    EXPECT_EQ(bottom, stamp) << field;
  }

  native.tree.workspaces.front().name = u"My Inbox";
  native.tree.workspaces.front().modified_at = At();
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  SyncRecord edited;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kWorkspace, inbox_id, &edited));
  EXPECT_EQ(Id(1).AsLowercaseString(),
            GetVersion(edited).stamp.device_tiebreak);
  EXPECT_GT(GetVersion(edited).stamp, bottom);
  EXPECT_EQ(bottom,
            std::get<WorkspaceRecord>(edited).field_versions.at("created_at"));
  SyncRecord merged;
  EXPECT_EQ(MergeDecision::kKeepExisting,
            MergeRecordFields(edited, bootstrap, &merged));
  EXPECT_EQ("My Inbox", std::get<WorkspaceRecord>(merged).name);
}

TEST(UnifiedSyncStoreTest,
     FirstNativeAttachmentRevivesTombstonedParentBeforeWritingChildren) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  HybridLogicalClock clock(Id(1).AsLowercaseString());
  NativeTreeSyncJournal journal(&store);

  const WorkspaceRecord old_workspace{.id = Id(2),
                                      .name = "Old workspace",
                                      .sort_key = "0",
                                      .created_at = At(),
                                      .modified_at = At(),
                                      .tombstone = true,
                                      .version = Version()};
  const WorkspaceRecord current_workspace{.id = Id(5),
                                          .name = "Current workspace",
                                          .sort_key = "1",
                                          .created_at = At(),
                                          .modified_at = At(),
                                          .version = Version()};
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(old_workspace));
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(current_workspace));
  TreeNodeRecord old_parent{.id = Id(3),
                            .workspace_id = old_workspace.id,
                            .kind = TreeNodeKind::kFolder,
                            .title = "Old folder",
                            .sort_key = "0",
                            .created_at = At(),
                            .modified_at = At(),
                            .tombstone = true,
                            .version = Version()};
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(old_parent));
  TreeNodeRecord deleted_page{.id = Id(6),
                              .workspace_id = current_workspace.id,
                              .kind = TreeNodeKind::kPage,
                              .title = "Deleted page",
                              .url = "https://example.test/deleted",
                              .sort_key = "1",
                              .created_at = At(),
                              .modified_at = At(),
                              .tombstone = true,
                              .version = Version(),
                              .target_kind = SharedTabTargetKind::kWeb};
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(deleted_page));

  NativeTreeSyncSnapshot native;
  native.tree.workspaces.push_back({.id = current_workspace.id,
                                    .name = u"Current workspace",
                                    .sort_key = "0",
                                    .created_at = At(),
                                    .modified_at = At()});
  native.tree.nodes.push_back({.id = old_parent.id,
                               .workspace_id = current_workspace.id,
                               .type = tab_tree::TreeNodeType::kFolder,
                               .title = u"New folder",
                               .sort_key = "0",
                               .created_at = At(),
                               .modified_at = At()});
  native.tree.nodes.push_back({.id = Id(4),
                               .workspace_id = current_workspace.id,
                               .parent_id = old_parent.id,
                               .type = tab_tree::TreeNodeType::kSavedPage,
                               .title = u"Child page",
                               .url = GURL("https://example.test/child"),
                               .sort_key = "0",
                               .created_at = At(),
                               .modified_at = At()});
  // This is a live stale row with the same ID as a genuine deletion. It has
  // no children and does not cross a Workspace boundary, so it must stay
  // deleted after the first attachment.
  native.tree.nodes.push_back({.id = deleted_page.id,
                               .workspace_id = current_workspace.id,
                               .type = tab_tree::TreeNodeType::kSavedPage,
                               .title = u"Stale deleted page",
                               .url = GURL("https://example.test/deleted"),
                               .sort_key = "2",
                               .created_at = At(),
                               .modified_at = At()});

  const int64_t outbox_before = store.PendingOutboxCount();
  bool wrote = false;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  EXPECT_TRUE(wrote);
  EXPECT_EQ(outbox_before + 2, store.PendingOutboxCount());
  SyncRecord revived;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, old_parent.id, &revived));
  EXPECT_FALSE(IsTombstone(revived));
  EXPECT_EQ("New folder", std::get<TreeNodeRecord>(revived).title);
  SyncRecord child;
  ASSERT_EQ(Result::kOk, store.GetRecord(EntityType::kTreeNode, Id(4), &child));
  EXPECT_EQ(old_parent.id, std::get<TreeNodeRecord>(child).parent_id);
  SyncRecord still_deleted;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, deleted_page.id,
                            &still_deleted));
  EXPECT_TRUE(IsTombstone(still_deleted));

  const int64_t outbox_after_first_attachment = store.PendingOutboxCount();
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  EXPECT_EQ(outbox_after_first_attachment, store.PendingOutboxCount());
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, deleted_page.id,
                            &still_deleted));
  EXPECT_TRUE(IsTombstone(still_deleted));

  // Once the native side actually observed the deletion, an explicit undo is
  // a new local edit, not a repeatedly captured stale projection.
  native.tree.nodes.back().tombstone = true;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  native.tree.nodes.back().tombstone = false;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  EXPECT_TRUE(wrote);
  SyncRecord undone;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, deleted_page.id, &undone));
  EXPECT_FALSE(IsTombstone(undone));
  EXPECT_EQ(deleted_page.title, std::get<TreeNodeRecord>(undone).title);
}

}  // namespace
}  // namespace ahoi::sync
