// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"

namespace ahoi::sidebar {
namespace {

TEST_F(SidebarTreeViewTest,
       TemporaryMixedSplitUsesTreeFolderAndUndoProjection) {
  gfx::ScopedAnimationDurationScaleMode disable_animations(
      gfx::ScopedAnimationDurationScaleMode::ZERO_DURATION);
  const auto workspace = MakeWorkspace();
  auto temporary =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Temporary", "a");
  temporary.is_temporary = true;
  auto saved = MakeNode(workspace, std::nullopt,
                        tab_tree::TreeNodeType::kSavedPage, u"Saved", "b");
  using Result = tab_tree::TabTreeStore::Result;
  ASSERT_EQ(Result::kOk, store_.CreateWorkspace(workspace));
  ASSERT_EQ(Result::kOk, store_.CreateTemporaryPage(temporary));
  ASSERT_EQ(Result::kOk, store_.CreateNode(saved));
  ASSERT_EQ(Result::kOk, store_.GetNode(saved.id, &saved));
  auto tree = NewTreeView();
  ASSERT_EQ(Result::kOk, controller_->ActivateWorkspace(workspace.id));
  delegate_.split_groups = {{temporary.id, saved.id}};
  delegate_.split_visual_data = split_tabs::SplitTabVisualData(
      split_tabs::SplitTabLayout::kSideBySide, 0.75);
  const gfx::Rect viewport(0, 0, 240, 256);
  tree->SetRuntimeCompositeSuppressedNodes({temporary.id, saved.id});
  tree->SynchronizeRowsForTesting(viewport);
  EXPECT_EQ(nullptr, tree->GetMaterializedRowForTesting(temporary.id));
  EXPECT_EQ(nullptr, tree->GetMaterializedRowForTesting(saved.id));

  base::Uuid folder;
  ASSERT_EQ(Result::kOk, controller_->CreateGroupAroundNodes(
                             {temporary.id, saved.id}, u"Manual folder",
                             base::Time::Now(), &folder));
  ASSERT_EQ(Result::kOk, controller_->ExpandNode(folder));
  tree->SetRuntimeCompositeSuppressedNodes({});
  tree->SynchronizeRowsForTesting(viewport);
  auto* first = tree->GetMaterializedRowForTesting(temporary.id);
  auto* second = tree->GetMaterializedRowForTesting(saved.id);
  ASSERT_NE(nullptr, first);
  ASSERT_NE(nullptr, second);
  EXPECT_TRUE(first->is_split_segment_for_testing());
  EXPECT_TRUE(second->is_split_segment_for_testing());
  EXPECT_EQ(first->y(), second->y());
  EXPECT_LT(first->x(), second->x());
  EXPECT_TRUE(controller_->view_model().GetNode(temporary.id)->is_temporary);
  ASSERT_TRUE(controller_->CollapseNode(folder));
  tree->SynchronizeRowsForTesting(viewport);
  EXPECT_EQ(nullptr, tree->GetMaterializedRowForTesting(temporary.id));

  ASSERT_EQ(Result::kOk, controller_->UndoLastMutation());
  // The host routes the restored root unit back to its existing runtime row.
  // This fixture covers the real store/view boundary, not the host/native tab
  // routing predicate or restart; those require the candidate-bound journey.
  tree->SetRuntimeCompositeSuppressedNodes({temporary.id, saved.id});
  tree->SynchronizeRowsForTesting(viewport);
  EXPECT_EQ(nullptr, tree->GetMaterializedRowForTesting(temporary.id));
  EXPECT_EQ(nullptr, tree->GetMaterializedRowForTesting(saved.id));
  tab_tree::TreeNode restored;
  ASSERT_EQ(Result::kOk, store_.GetNode(temporary.id, &restored));
  EXPECT_EQ(temporary, restored);
  ASSERT_EQ(Result::kOk, store_.GetNode(saved.id, &restored));
  EXPECT_EQ(saved, restored);
  EXPECT_EQ((std::vector<std::vector<base::Uuid>>{{temporary.id, saved.id}}),
            delegate_.split_groups);
}

}  // namespace
}  // namespace ahoi::sidebar
