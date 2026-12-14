// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/session_actions.h"

#include "ahoi/browser/session/portable_workspace_import_destination.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/uuid.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control::session_actions {
namespace {

using session::PortableDestinationKind;
using session::PortableImportDestination;

PortableImportDestination WithWorkspace(PortableDestinationKind kind) {
  PortableImportDestination destination;
  destination.workspaces.push_back(
      {base::Uuid::GenerateRandomV4(), u"Probe", kind});
  return destination;
}

// The export of a workspace without saved pages has one record, the workspace.
TEST(PortableImportCountsTest, ANewWorkspaceWithoutPagesIsImported) {
  const PortableImportCounts counts =
      CountPortableImport(WithWorkspace(PortableDestinationKind::kNew));
  EXPECT_EQ(counts.imported, 1);
  EXPECT_EQ(counts.skipped, 0);
  EXPECT_FALSE(counts.conflicts);
}

TEST(PortableImportCountsTest, AWorkspaceAlreadyPresentIsSkipped) {
  const PortableImportCounts counts =
      CountPortableImport(WithWorkspace(PortableDestinationKind::kIdentical));
  EXPECT_EQ(counts.imported, 0);
  EXPECT_EQ(counts.skipped, 1);
  EXPECT_FALSE(counts.conflicts);
}

TEST(PortableImportCountsTest, AConflictingWorkspaceIsNotAlreadyPresent) {
  const PortableImportCounts counts =
      CountPortableImport(WithWorkspace(PortableDestinationKind::kConflict));
  EXPECT_EQ(counts.imported, 0);
  EXPECT_EQ(counts.skipped, 1);
  EXPECT_TRUE(counts.conflicts);
}

TEST(PortableImportCountsTest, PagesCountNextToTheirWorkspace) {
  PortableImportDestination destination =
      WithWorkspace(PortableDestinationKind::kNew);
  destination.new_nodes = 2;
  destination.new_splits = 1;
  destination.identical_archives = 1;
  destination.conflicting_nodes = 1;
  const PortableImportCounts counts = CountPortableImport(destination);
  EXPECT_EQ(counts.imported, 4);
  EXPECT_EQ(counts.skipped, 2);
  EXPECT_TRUE(counts.conflicts);
}

TEST(PortableImportOutcomeTest, ACommittedImportReportsItsCounts) {
  const ControlResult result = PortableImportOutcome(
      SessionBridge::PortableImportResult::kImported,
      PortableImportCounts{.imported = 2, .skipped = 1});
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.value.FindInt("imported"), 2);
  EXPECT_EQ(result.value.FindInt("skipped"), 1);
  EXPECT_FALSE(result.value.contains("commit"));
}

TEST(PortableImportOutcomeTest, NoChangesImportedNothing) {
  const ControlResult result = PortableImportOutcome(
      SessionBridge::PortableImportResult::kNoChanges,
      PortableImportCounts{.imported = 2, .skipped = 1});
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.value.FindInt("imported"), 0);
  EXPECT_EQ(result.value.FindInt("skipped"), 3);
}

TEST(PortableImportOutcomeTest, AFailedCommitIsAnError) {
  const PortableImportCounts counts{.imported = 2};
  EXPECT_EQ(PortableImportOutcome(SessionBridge::PortableImportResult::kFailed,
                                  counts)
                .error_code,
            "job_failed");
  EXPECT_EQ(PortableImportOutcome(
                SessionBridge::PortableImportResult::kConflict, counts)
                .error_code,
            "conflict");
}

class WorkspaceExportFileTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(root_.CreateUniqueTempDir());
    // The real path, so the test does not pass through the symlink in /var.
    const base::FilePath root = base::MakeAbsoluteFilePath(root_.GetPath());
    downloads_ = root.AppendASCII("Downloads");
    elsewhere_ = root.AppendASCII("elsewhere");
    ASSERT_TRUE(base::CreateDirectory(downloads_));
    ASSERT_TRUE(base::CreateDirectory(elsewhere_));
  }

  std::string Error(const base::FilePath& path) {
    const std::optional<ControlResult> error =
        WriteExportFile(downloads_, path, "new");
    return error ? error->error_code : std::string();
  }

  base::ScopedTempDir root_;
  base::FilePath downloads_;
  base::FilePath elsewhere_;
};

TEST_F(WorkspaceExportFileTest, WritesANewFileIntoTheDownloadFolder) {
  const base::FilePath path = downloads_.AppendASCII("export.ahoi");
  EXPECT_EQ(Error(path), "");
  std::string content;
  ASSERT_TRUE(base::ReadFileToString(path, &content));
  EXPECT_EQ(content, "new");
}

TEST_F(WorkspaceExportFileTest, RefusesEveryOtherPlace) {
  EXPECT_EQ(Error(elsewhere_.AppendASCII("export.ahoi")), "not_allowed");
  EXPECT_FALSE(base::PathExists(elsewhere_.AppendASCII("export.ahoi")));
  // Below the folder is outside it too, and `..` cannot lead back out.
  const base::FilePath below = downloads_.AppendASCII("below");
  ASSERT_TRUE(base::CreateDirectory(below));
  EXPECT_EQ(Error(below.AppendASCII("export.ahoi")), "not_allowed");
  EXPECT_EQ(Error(downloads_.AppendASCII("..").AppendASCII("export.ahoi")),
            "not_allowed");
}

TEST_F(WorkspaceExportFileTest, NeverReplacesAFile) {
  const base::FilePath path = downloads_.AppendASCII("export.ahoi");
  ASSERT_TRUE(base::WriteFile(path, "old"));
  EXPECT_EQ(Error(path), "conflict");
  std::string content;
  ASSERT_TRUE(base::ReadFileToString(path, &content));
  EXPECT_EQ(content, "old");
}

#if BUILDFLAG(IS_POSIX)
TEST_F(WorkspaceExportFileTest, FollowsNoSymlink) {
  const base::FilePath target = elsewhere_.AppendASCII("target");
  const base::FilePath link = downloads_.AppendASCII("export.ahoi");
  ASSERT_TRUE(base::CreateSymbolicLink(target, link));
  EXPECT_EQ(Error(link), "invalid_params");
  EXPECT_FALSE(base::PathExists(target));

  const base::FilePath folder_link = downloads_.AppendASCII("folder");
  ASSERT_TRUE(base::CreateSymbolicLink(elsewhere_, folder_link));
  EXPECT_EQ(Error(folder_link.AppendASCII("export.ahoi")), "not_allowed");
  EXPECT_FALSE(base::PathExists(elsewhere_.AppendASCII("export.ahoi")));
}

TEST_F(WorkspaceExportFileTest, AcceptsBothSpellingsOfTheFolder) {
  const base::FilePath spelled = elsewhere_.AppendASCII("spelled");
  ASSERT_TRUE(base::CreateSymbolicLink(downloads_, spelled));
  // The setting names the folder through a link, the client names the target.
  EXPECT_FALSE(WriteExportFile(spelled, downloads_.AppendASCII("export.ahoi"),
                               "new"));
}
#endif

}  // namespace
}  // namespace ahoi::control::session_actions
