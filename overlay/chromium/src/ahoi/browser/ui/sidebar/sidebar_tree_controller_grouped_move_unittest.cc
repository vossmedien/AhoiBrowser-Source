// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

class SidebarTreeControllerGroupedMoveTest : public testing::Test {
 public:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(store_.Initialize(
        temp_dir_.GetPath().AppendASCII("SidebarTree.sqlite")));
  }

 protected:
  tab_tree::Workspace NewWorkspace(std::u16string name, std::string sort_key) {
    tab_tree::Workspace workspace;
    workspace.id = base::Uuid::GenerateRandomV4();
    workspace.name = std::move(name);
    workspace.icon = u"folder";
    workspace.sort_key = std::move(sort_key);
    workspace.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    workspace.modified_at = workspace.created_at;
    return workspace;
  }

  tab_tree::TreeNode NewFolder(const tab_tree::Workspace& workspace,
                               std::optional<base::Uuid> parent_id,
                               std::u16string title,
                               std::string sort_key) {
    tab_tree::TreeNode node;
    node.id = base::Uuid::GenerateRandomV4();
    node.workspace_id = workspace.id;
    node.parent_id = parent_id;
    node.type = tab_tree::TreeNodeType::kFolder;
    node.title = std::move(title);
    node.sort_key = std::move(sort_key);
    node.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    node.modified_at = node.created_at;
    return node;
  }

  tab_tree::TreeNode NewPage(const tab_tree::Workspace& workspace,
                             std::optional<base::Uuid> parent_id,
                             std::u16string title,
                             std::string sort_key) {
    tab_tree::TreeNode node =
        NewFolder(workspace, parent_id, std::move(title), std::move(sort_key));
    node.type = tab_tree::TreeNodeType::kSavedPage;
    node.url = GURL("https://example.test/");
    return node;
  }

  base::ScopedTempDir temp_dir_;
  tab_tree::TabTreeStore store_;
};

TEST_F(SidebarTreeControllerGroupedMoveTest,
       GroupedMoveOfFoldersAndPagesMovesEverythingToAnotherWorkspace) {
  tab_tree::Workspace source = NewWorkspace(u"Voss", "a");
  tab_tree::Workspace destination = NewWorkspace(u"development-host", "b");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(source));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(destination));
  tab_tree::TreeNode folder = NewFolder(source, std::nullopt, u"Folder", "a");
  tab_tree::TreeNode inside = NewPage(source, folder.id, u"Inside", "a");
  tab_tree::TreeNode loose = NewPage(source, std::nullopt, u"Loose", "b");
  for (const tab_tree::TreeNode& node : {folder, inside, loose}) {
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(node));
  }

  SidebarTreeController controller(&store_);
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller.ActivateWorkspace(source.id));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller.ExpandNode(folder.id));

  // Every visible row of the Workspace is selected, the folder's child too.
  const SidebarTreeController::DropExecutionResult move =
      controller.PerformGroupedDrop(
          {folder.id, inside.id, loose.id},
          {.workspace_id = destination.id,
           .target_node_id = std::nullopt,
           .position = SidebarTreeController::DropPosition::kInside},
          SidebarTreeController::DropOperation::kMove,
          base::Time::UnixEpoch() + base::Seconds(2));
  ASSERT_TRUE(move.ok());

  tab_tree::TreeNode moved_folder;
  tab_tree::TreeNode moved_inside;
  tab_tree::TreeNode moved_loose;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(folder.id, &moved_folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(inside.id, &moved_inside));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(loose.id, &moved_loose));
  EXPECT_EQ(destination.id, moved_folder.workspace_id);
  EXPECT_EQ(destination.id, moved_inside.workspace_id);
  EXPECT_EQ(folder.id, moved_inside.parent_id);
  EXPECT_EQ(destination.id, moved_loose.workspace_id);
  EXPECT_FALSE(moved_folder.parent_id.has_value());
  EXPECT_FALSE(moved_loose.parent_id.has_value());
  EXPECT_LT(moved_folder.sort_key, moved_loose.sort_key);

  std::vector<tab_tree::TreeNode> remaining;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetChildren(source.id, std::nullopt, &remaining));
  EXPECT_TRUE(remaining.empty());
}

}  // namespace
}  // namespace ahoi::sidebar
