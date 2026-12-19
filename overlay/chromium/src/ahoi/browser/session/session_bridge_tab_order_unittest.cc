// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <vector>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "base/time/time.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

using test_support::SessionBridgeTest;

TEST_F(SessionBridgeTest, NativeTemporaryTabMovePersistsSharedTreeOrder) {
  TabStripModel* model = browser()->GetTabStripModel();
  ASSERT_TRUE(model);
  AddTab(browser(), GURL("https://example.test/first"));
  task_environment()->RunUntilIdle();
  tabs::TabInterface* first = model->GetActiveTab();
  ASSERT_TRUE(first);
  const auto first_id = bridge_->FindSharedTreeNodeIdForTab(first);
  ASSERT_TRUE(first_id);

  AddTab(browser(), GURL("https://example.test/second"));
  task_environment()->RunUntilIdle();
  tabs::TabInterface* second = model->GetActiveTab();
  ASSERT_TRUE(second);
  const auto second_id = bridge_->FindSharedTreeNodeIdForTab(second);
  ASSERT_TRUE(second_id);
  ASSERT_NE(first_id, second_id);

  // The sidebar can display this order before the native strip catches up.
  // The explicit drop relation must therefore use tree rows, not the native
  // indices (which are already second, first in this fixture).
  bridge_->RequestTemporaryTabOrderSync(second, *first_id,
                                        /*before_target=*/true);
  task_environment()->RunUntilIdle();
  std::vector<tab_tree::TreeNode> explicit_drop_roots;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->GetChildren(
                *bridge_->GetWorkspaceForTab(first), std::nullopt,
                &explicit_drop_roots));
  ASSERT_EQ(2u, explicit_drop_roots.size());
  EXPECT_EQ(*second_id, explicit_drop_roots.front().id);

  // Simulate concurrent appends on two Macs. Both native orders must be
  // persistable regardless of the UUID tie-break in GetChildren().
  const auto workspace_id = bridge_->GetWorkspaceForTab(first);
  ASSERT_TRUE(workspace_id);
  for (const auto& id : {*first_id, *second_id}) {
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
              bridge_->tab_tree_store()->MoveNode(
                  id, *workspace_id, std::nullopt, "@@", base::Time::Now()));
  }
  ASSERT_EQ(0, model->GetIndexOfTab(second));
  model->MoveWebContentsAt(0, 1, /*select_after_move=*/false);
  task_environment()->RunUntilIdle();
  ASSERT_EQ(1, model->GetIndexOfTab(second));
  std::vector<tab_tree::TreeNode> aligned;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->GetChildren(*workspace_id, std::nullopt,
                                                   &aligned));
  ASSERT_EQ(2u, aligned.size());
  EXPECT_EQ(*first_id, aligned.front().id);
  model->MoveWebContentsAt(1, 0, /*select_after_move=*/false);
  task_environment()->RunUntilIdle();

  std::vector<tab_tree::TreeNode> roots;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->GetChildren(
                *bridge_->GetWorkspaceForTab(first), std::nullopt, &roots));
  ASSERT_EQ(2u, roots.size());
  EXPECT_LT(roots[0].sort_key, roots[1].sort_key);
  EXPECT_EQ(*second_id, roots[0].id);
  EXPECT_EQ(*first_id, roots[1].id);
}

}  // namespace
}  // namespace ahoi
