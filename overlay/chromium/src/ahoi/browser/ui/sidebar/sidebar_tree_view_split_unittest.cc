// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

// The divider area and the insertion marker once took the last child slot from
// each other on every layout, which laid out the sidebar again each frame.
TEST_F(SidebarTreeViewTest, RestingSplitSettlesAndOnlyActiveSplitIsFilled) {
  tab_tree::Workspace workspace = MakeWorkspace();
  std::vector<tab_tree::TreeNode> pages;
  for (const char* key : {"a", "b", "c", "d"}) {
    pages.push_back(MakeNode(workspace, std::nullopt,
                             tab_tree::TreeNodeType::kSavedPage, u"Page", key));
  }
  auto view = NewTreeView();
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(
      controller_->view_model().ReplaceChildren(std::nullopt, pages));
  delegate_.split_groups = {{pages[0].id, pages[1].id, pages[2].id}};
  view->OnSplitGroupsChanged();
  const gfx::Rect visible(0, 0, 240, 320);
  view->SynchronizeRowsForTesting(visible);
  view->SynchronizeRowsForTesting(visible);
  const views::View::Views settled = view->children();
  view->SynchronizeRowsForTesting(visible);
  EXPECT_TRUE(std::ranges::equal(settled, view->children()));

  ASSERT_TRUE(controller_->view_model().SetSelectedNode(pages[3].id));
  EXPECT_FALSE(view->IsSplitSelectedForTesting(pages[0].id));
  ASSERT_TRUE(controller_->view_model().SetSelectedNode(pages[1].id));
  EXPECT_TRUE(view->IsSplitSelectedForTesting(pages[0].id));
}

}  // namespace ahoi::sidebar
