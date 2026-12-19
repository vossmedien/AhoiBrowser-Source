// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/cstring_view.h"
#include "base/test/bind.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "sql/test/scoped_error_expecter.h"
#include "sql/test/test_helpers.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::tab_tree {

class AhoiTabTreePersistenceTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(directory_.CreateUniqueTempDir());
    path_ = directory_.GetPath().AppendASCII("Tree.sqlite");
    store_ = std::make_unique<TabTreeStore>();
    ASSERT_TRUE(store_->Initialize(path_));
    Workspace workspace;
    workspace.id = base::Uuid::GenerateRandomV4();
    workspace.name = u"Local workspace";
    workspace.sort_key = "a";
    workspace.created_at = base::Time::Now();
    workspace.modified_at = workspace.created_at;
    ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(workspace));
    ASSERT_EQ(TabTreeStore::Result::kOk,
              store_->ExportPersistenceSnapshot(&initial_));
    ASSERT_TRUE(initial_.sync_baseline_receipt.empty());
  }

  std::string QueryPragmaString(base::cstring_view sql_text) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store_->sequence_checker_);
    sql::Statement stmt(store_->db_.GetUniqueStatement(sql_text));
    return stmt.Step() ? stmt.ColumnString(0) : std::string();
  }

  int QueryPragmaInt(base::cstring_view sql_text) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(store_->sequence_checker_);
    sql::Statement stmt(store_->db_.GetUniqueStatement(sql_text));
    return stmt.Step() ? stmt.ColumnInt(0) : -1;
  }

  base::ScopedTempDir directory_;
  base::FilePath path_;
  std::unique_ptr<TabTreeStore> store_;
  TabTreeStore::PersistenceSnapshot initial_;
};

TEST_F(AhoiTabTreePersistenceTest, ReceiptSurvivesLocalEditsAndDiskReload) {
  auto applied = initial_;
  applied.sync_baseline_receipt = "opaque-baseline";
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->ReplacePersistenceSnapshot(applied));
  auto local = applied.tree;
  local.workspaces.front().name = u"Local import";
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->ReplaceWithSnapshot(local));
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(
                local.workspaces.front().id, u"Local edit", u"code",
                std::nullopt, base::Time::Now()));

  TabTreeStore::PersistenceSnapshot edited;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->ExportPersistenceSnapshot(&edited));
  EXPECT_EQ(applied.sync_baseline_receipt, edited.sync_baseline_receipt);
  EXPECT_EQ(u"Local edit", edited.tree.workspaces.front().name);
  store_.reset();
  TabTreeStore reloaded;
  ASSERT_TRUE(reloaded.Initialize(path_));
  TabTreeStore::PersistenceSnapshot persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            reloaded.ExportPersistenceSnapshot(&persisted));
  EXPECT_EQ(edited, persisted);
}

TEST_F(AhoiTabTreePersistenceTest, ReceiptWriteFailureRollsBackTheWholeTree) {
  initial_.sync_baseline_receipt = "previous-baseline";
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->ReplacePersistenceSnapshot(initial_));
  store_.reset();
  {
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(path_));
    // Chromium disables triggers on the production connection. A CHECK
    // constraint must reject the actual final receipt write, even with REPLACE.
    ASSERT_TRUE(
        database.Execute("CREATE TABLE guarded_meta("
                         "key LONGVARCHAR NOT NULL UNIQUE PRIMARY KEY,"
                         "value LONGVARCHAR,"
                         "CHECK(key<>'sync_baseline_receipt' OR "
                         "value<>'rejected-baseline'));"
                         "INSERT INTO guarded_meta SELECT key,value FROM meta;"
                         "DROP TABLE meta;"
                         "ALTER TABLE guarded_meta RENAME TO meta;"));
  }
  store_ = std::make_unique<TabTreeStore>();
  ASSERT_TRUE(store_->Initialize(path_));
  auto rejected = initial_;
  rejected.tree.workspaces.front().name = u"Must not persist";
  rejected.sync_baseline_receipt = "rejected-baseline";
  {
    sql::test::ScopedErrorExpecter errors;
    errors.ExpectError(SQLITE_CONSTRAINT_CHECK);
    EXPECT_EQ(TabTreeStore::Result::kDatabaseError,
              store_->ReplacePersistenceSnapshot(rejected));
    EXPECT_TRUE(errors.SawExpectedErrors());
  }
  store_.reset();
  TabTreeStore reloaded;
  ASSERT_TRUE(reloaded.Initialize(path_));
  TabTreeStore::PersistenceSnapshot persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            reloaded.ExportPersistenceSnapshot(&persisted));
  EXPECT_EQ(initial_, persisted);
}

TEST_F(AhoiTabTreePersistenceTest, ReadingOldStoreDoesNotWriteAnEmptyReceipt) {
  store_.reset();
  sql::Database database(sql::test::kTestTag);
  ASSERT_TRUE(database.Open(path_));
  sql::Statement receipt(database.GetUniqueStatement(
      "SELECT value FROM meta WHERE key='sync_baseline_receipt'"));
  EXPECT_FALSE(receipt.Step());
  EXPECT_TRUE(receipt.Succeeded());
}

TEST_F(AhoiTabTreePersistenceTest, RevocationBeforeCommitKeepsTreeAndBaseline) {
  auto rejected = initial_;
  rejected.tree.workspaces.front().name = u"Must not persist";
  rejected.sync_baseline_receipt = "revoked-baseline";
  int checks = 0;
  EXPECT_EQ(TabTreeStore::Result::kCancelled,
            store_->ReplacePersistenceSnapshot(
                rejected, base::BindLambdaForTesting(
                              [&checks] { return ++checks == 1; })));
  EXPECT_EQ(2, checks);
  TabTreeStore::PersistenceSnapshot after;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->ExportPersistenceSnapshot(&after));
  EXPECT_EQ(initial_, after);
}

TEST_F(AhoiTabTreePersistenceTest,
       OnDiskStoreUsesWalModeWithoutFullFsyncAndCheckpointsCleanly) {
  EXPECT_EQ("wal", QueryPragmaString("PRAGMA journal_mode"));
  EXPECT_EQ(0, QueryPragmaInt("PRAGMA fullfsync"));
  // WAL default in Chromium sql::Database is PRAGMA synchronous = NORMAL (1).
  EXPECT_EQ(1, QueryPragmaInt("PRAGMA synchronous"));

  EXPECT_TRUE(store_->Checkpoint());
  const base::FilePath wal_path = sql::Database::WriteAheadLogPath(path_);
  if (base::PathExists(wal_path)) {
    EXPECT_EQ(0, base::GetFileSize(wal_path).value_or(-1));
  }

  store_.reset();
  EXPECT_FALSE(base::PathExists(wal_path));

  TabTreeStore reloaded;
  ASSERT_TRUE(reloaded.Initialize(path_));
  TabTreeStore::PersistenceSnapshot persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            reloaded.ExportPersistenceSnapshot(&persisted));
  EXPECT_EQ(initial_, persisted);
}

}  // namespace ahoi::tab_tree
