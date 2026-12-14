// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/tab_tree_recovery.h"

#include "base/files/file_util.h"
#include "base/files/file_enumerator.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::session {
namespace {

TEST(TabTreeRecoveryTest, OnlyConfirmedCorruptionPermitsReplacement) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto copy = directory.GetPath().AppendASCII("inspection.sqlite");
  ASSERT_TRUE(base::WriteFile(copy, "not a SQLite database"));
  EXPECT_EQ(FailedTreeInspection::kCorrupt, InspectFailedTree(copy));
  EXPECT_EQ(FailedTreeInspection::kIndeterminate,
            InspectFailedTree(directory.GetPath()));
}

TEST(TabTreeRecoveryTest, QuarantinesUnreadableDatabaseWithoutBackup) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const base::FilePath database = directory.GetPath().AppendASCII("Ahoi Tab Tree");
  ASSERT_TRUE(base::WriteFile(database, ""));

  EXPECT_EQ(TabTreeRecoveryResult::kNoUsableBackup,
            RestoreTabTreeRecoveryPoint(database, base::FilePath(), false));
  EXPECT_FALSE(base::PathExists(database));
  base::FileEnumerator files(directory.GetPath(), true,
                              base::FileEnumerator::FILES);
  EXPECT_FALSE(files.Next().empty());
}

TEST(TabTreeRecoveryTest, RestoresOnlyFromExistingRecoveryCopy) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const base::FilePath database = directory.GetPath().AppendASCII("Ahoi Tab Tree");
  const base::FilePath verified = directory.GetPath().AppendASCII("verified.sqlite");
  ASSERT_TRUE(base::WriteFile(database, "bad!"));
  ASSERT_TRUE(base::WriteFile(verified, "good"));
  ASSERT_TRUE(SaveTabTreeRecoveryPoint(verified, database));
  const auto points = TabTreeRecoveryPoints(database);
  ASSERT_EQ(points.size(), 1u);
  const base::FilePath& recovery = points.front();
  ASSERT_FALSE(recovery.empty());

  EXPECT_EQ(TabTreeRecoveryResult::kRestored,
            RestoreTabTreeRecoveryPoint(database, recovery, false));
  std::string restored;
  ASSERT_TRUE(base::ReadFileToString(database, &restored));
  EXPECT_EQ("good", restored);
}

TEST(TabTreeRecoveryTest, RejectsEmptyBackupBeforeMovingOriginal) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const auto database = directory.GetPath().AppendASCII("Ahoi Tab Tree");
  const auto empty = directory.GetPath().AppendASCII("empty.sqlite");
  ASSERT_TRUE(base::WriteFile(database, "unreadable"));
  ASSERT_TRUE(base::WriteFile(empty, ""));
  EXPECT_FALSE(SaveTabTreeRecoveryPoint(empty, database));
  EXPECT_EQ(TabTreeRecoveryResult::kFilesystemError,
            RestoreTabTreeRecoveryPoint(database, empty, false));
  std::string contents;
  ASSERT_TRUE(base::ReadFileToString(database, &contents));
  EXPECT_EQ("unreadable", contents);
}

TEST(TabTreeRecoveryTest, LeavesNewerSchemaDatabaseInPlace) {
  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  const base::FilePath database = directory.GetPath().AppendASCII("Ahoi Tab Tree");
  ASSERT_TRUE(base::WriteFile(database, "new!"));

  EXPECT_EQ(TabTreeRecoveryResult::kTooNewSchema,
            RestoreTabTreeRecoveryPoint(database, base::FilePath(), true));
  EXPECT_TRUE(base::PathExists(database));
}

}  // namespace
}  // namespace ahoi::session
