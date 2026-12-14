// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// "Collapse all folders" (#117 K5): one command closes every folder of the
// Workspace, nested ones included, and changes no saved row.

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

using Result = tab_tree::TabTreeStore::Result;

class SidebarTreeControllerCollapseTest : public testing::Test {
 public:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(
        store_.Initialize(temp_dir_.GetPath().AppendASCII("Collapse.sqlite")));
    workspace_.id = base::Uuid::GenerateRandomV4();
    workspace_.name = u"Research";
    workspace_.icon = u"folder";
    workspace_.sort_key = "a";
    workspace_.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    workspace_.modified_at = workspace_.created_at;
    ASSERT_EQ(Result::kOk, store_.CreateWorkspace(workspace_));
  }

 protected:
  tab_tree::TreeNode AddNode(tab_tree::TreeNodeType type,
                             std::optional<base::Uuid> parent_id,
                             std::u16string title,
                             std::string sort_key) {
    tab_tree::TreeNode node;
    node.id = base::Uuid::GenerateRandomV4();
    node.workspace_id = workspace_.id;
    node.parent_id = parent_id;
    node.type = type;
    node.title = std::move(title);
    if (type == tab_tree::TreeNodeType::kSavedPage) {
      node.url = GURL("https://example.test/");
    }
    node.sort_key = std::move(sort_key);
    node.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    node.modified_at = node.created_at;
    EXPECT_EQ(Result::kOk, store_.CreateNode(node));
    return node;
  }

  base::ScopedTempDir temp_dir_;
  tab_tree::TabTreeStore store_;
  tab_tree::Workspace workspace_;
};

TEST_F(SidebarTreeControllerCollapseTest, ClosesNestedFoldersAndKeepsRows) {
  using enum tab_tree::TreeNodeType;
  const tab_tree::TreeNode outer =
      AddNode(kFolder, std::nullopt, u"Outer", "a");
  const tab_tree::TreeNode inner = AddNode(kFolder, outer.id, u"Inner", "a");
  const tab_tree::TreeNode deep = AddNode(kSavedPage, inner.id, u"Deep", "a");
  const tab_tree::TreeNode other =
      AddNode(kFolder, std::nullopt, u"Other", "b");
  const tab_tree::TreeNode other_page =
      AddNode(kSavedPage, other.id, u"Page", "a");
  const tab_tree::TreeNode loose =
      AddNode(kSavedPage, std::nullopt, u"Loose", "c");

  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));
  EXPECT_FALSE(controller.view_model().HasExpandedFolder());
  EXPECT_FALSE(controller.CollapseAllFolders());
  for (const base::Uuid& id : {outer.id, inner.id, other.id}) {
    ASSERT_EQ(Result::kOk, controller.ExpandNode(id));
  }
  ASSERT_EQ(6U, controller.view_model().rows().size());
  ASSERT_TRUE(controller.SelectNode(deep.id));
  EXPECT_TRUE(controller.view_model().HasExpandedFolder());

  EXPECT_TRUE(controller.CollapseAllFolders());
  const auto& rows = controller.view_model().rows();
  ASSERT_EQ(3U, rows.size());
  EXPECT_EQ(outer.id, rows[0].node_id);
  EXPECT_EQ(other.id, rows[1].node_id);
  EXPECT_EQ(loose.id, rows[2].node_id);
  EXPECT_FALSE(controller.view_model().HasExpandedFolder());
  // The selection inside a closed folder moves to the outermost folder.
  EXPECT_EQ(outer.id, controller.view_model().selected_node_id());

  // Opening the outer folder again shows its subfolder closed.
  ASSERT_EQ(Result::kOk, controller.ExpandNode(outer.id));
  ASSERT_EQ(4U, controller.view_model().rows().size());
  EXPECT_EQ(inner.id, controller.view_model().rows()[1].node_id);
  EXPECT_FALSE(controller.view_model().IsExpanded(inner.id));

  // Nothing was removed from the store.
  for (const tab_tree::TreeNode* node :
       {&outer, &inner, &deep, &other, &other_page, &loose}) {
    tab_tree::TreeNode stored;
    ASSERT_EQ(Result::kOk, store_.GetNode(node->id, &stored));
    EXPECT_FALSE(stored.tombstone);
  }
}

}  // namespace
}  // namespace ahoi::sidebar
