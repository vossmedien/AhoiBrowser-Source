// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>

#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

TEST_F(SidebarTreeViewTest, LocalSelectionGlidesWithoutMovingSavedRows) {
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);
  const auto workspace = MakeWorkspace();
  const auto first = MakeNode(workspace, std::nullopt,
      tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const auto second = MakeNode(workspace, std::nullopt,
      tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  auto* tree = widget->SetContentsView(NewTreeView());
  widget->Show();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {first, second}));
  tree->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  tree->CompleteRowBoundsAnimationForTesting();
  ASSERT_TRUE(controller_->SelectNode(first.id));
  auto* row = tree->GetMaterializedRowForTesting(second.id);
  ASSERT_TRUE(row);
  const gfx::Rect previous_bounds = row->bounds();
  ASSERT_TRUE(controller_->SelectNode(second.id));
  EXPECT_TRUE(tree->IsSlidingTo(row));
  EXPECT_EQ(previous_bounds, row->bounds());
  tree->SetReducedMotion(true);
  EXPECT_FALSE(tree->IsSlidingTo(row));
  ASSERT_TRUE(controller_->SelectNode(first.id));
  EXPECT_FALSE(tree->IsSlidingTo(tree->GetMaterializedRowForTesting(first.id)));
}

TEST_F(SidebarTreeViewTest, DropGhostGapSlidesFollowingRowsAndFollowsTheSlot) {
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode source = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const tab_tree::TreeNode second = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  const tab_tree::TreeNode third = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"C", "c");

  auto view = NewTreeView();
  SidebarTreeView* const tree_view = view.get();
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  widget->SetContentsView(std::move(view));
  widget->Show();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {source, second, third}));
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  constexpr int kRow = SidebarTreeRowView::kRowHeight;
  SidebarTreeRowView* second_row =
      tree_view->GetMaterializedRowForTesting(second.id);
  SidebarTreeRowView* third_row =
      tree_view->GetMaterializedRowForTesting(third.id);
  ASSERT_TRUE(second_row && third_row);
  ASSERT_EQ(kRow, second_row->y());
  ASSERT_EQ(2 * kRow, third_row->y());

  const auto indicator_before = [&](const tab_tree::TreeNode& target,
                                    int target_y) {
    SidebarTreeView::DropIndicator indicator;
    indicator.source_node_id = source.id;
    indicator.target_node_id = target.id;
    indicator.target_bounds = gfx::Rect(0, target_y, 240, kRow);
    indicator.position = SidebarTreeController::DropPosition::kBefore;
    indicator.operation = SidebarTreeController::DropOperation::kCopy;
    return indicator;
  };

  // Slot before B: B and C slide down by one row, they do not jump.
  tree_view->SetDropIndicatorForTesting(indicator_before(second, kRow));
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  EXPECT_TRUE(tree_view->row_bounds_animation_running_for_testing());
  EXPECT_EQ(kRow, second_row->y());
  tree_view->CompleteRowBoundsAnimationForTesting();
  EXPECT_EQ(2 * kRow, second_row->y());
  EXPECT_EQ(3 * kRow, third_row->y());

  // Moving the slot to before C closes the gap above C again without any other
  // layout trigger; B returns, C keeps its offset.
  tree_view->SetDropIndicatorForTesting(indicator_before(third, 2 * kRow));
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  tree_view->CompleteRowBoundsAnimationForTesting();
  EXPECT_EQ(kRow, second_row->y());
  EXPECT_EQ(3 * kRow, third_row->y());

  // Leaving the sidebar closes the gap.
  tree_view->SetDropIndicatorForTesting(std::nullopt);
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  tree_view->CompleteRowBoundsAnimationForTesting();
  EXPECT_EQ(2 * kRow, third_row->y());
}

TEST_F(SidebarTreeViewTest, DropGhostGapJumpsWithReducedMotion) {
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ASSERT_TRUE(render_mode);

  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode source = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const tab_tree::TreeNode second = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");

  auto view = NewTreeView();
  SidebarTreeView* const tree_view = view.get();
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  widget->SetContentsView(std::move(view));
  widget->Show();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {source, second}));
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  constexpr int kRow = SidebarTreeRowView::kRowHeight;

  SidebarTreeView::DropIndicator indicator;
  indicator.source_node_id = source.id;
  indicator.target_node_id = second.id;
  indicator.target_bounds = gfx::Rect(0, kRow, 240, kRow);
  indicator.position = SidebarTreeController::DropPosition::kBefore;
  indicator.operation = SidebarTreeController::DropOperation::kCopy;
  tree_view->SetDropIndicatorForTesting(indicator);
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
  EXPECT_FALSE(tree_view->row_bounds_animation_running_for_testing());
  EXPECT_EQ(2 * kRow,
            tree_view->GetMaterializedRowForTesting(second.id)->y());
}

TEST_F(SidebarTreeViewTest,
       DropGhostGapShiftsSourceRowWhenDraggingUpwardWithoutOverlap) {
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ASSERT_TRUE(render_mode);

  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode first = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const tab_tree::TreeNode second = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  const tab_tree::TreeNode third = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"C", "c");

  auto view = NewTreeView();
  SidebarTreeView* const tree_view = view.get();
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  widget->SetContentsView(std::move(view));
  widget->Show();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {first, second, third}));
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 200));
  constexpr int kRow = SidebarTreeRowView::kRowHeight;

  // Drag the third row upward to before the first row: the ghost takes y = 0
  // and every row — including the source row — shifts down by one row height
  // so no two materialized rows share the same y.
  SidebarTreeView::DropIndicator indicator;
  indicator.source_node_id = third.id;
  indicator.target_node_id = first.id;
  indicator.target_bounds = gfx::Rect(0, 0, 240, kRow);
  indicator.position = SidebarTreeController::DropPosition::kBefore;
  indicator.operation = SidebarTreeController::DropOperation::kMove;
  tree_view->SetDropIndicatorForTesting(indicator);
  tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 200));

  ASSERT_TRUE(tree_view->drop_ghost_visible_for_testing());
  EXPECT_EQ(0, tree_view->drop_ghost_bounds_for_testing().y());
  EXPECT_EQ(kRow, tree_view->drop_ghost_bounds_for_testing().height());
  EXPECT_EQ(gfx::ALIGN_TO_HEAD,
            tree_view->drop_ghost_horizontal_alignment_for_testing());
  EXPECT_EQ(kRow, tree_view->GetMaterializedRowForTesting(first.id)->y());
  EXPECT_EQ(2 * kRow, tree_view->GetMaterializedRowForTesting(second.id)->y());
  EXPECT_EQ(3 * kRow, tree_view->GetMaterializedRowForTesting(third.id)->y());
}

TEST_F(SidebarTreeViewTest, DropGhostHeightFollowsSidebarDensity) {
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ASSERT_TRUE(render_mode);

  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode first = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const tab_tree::TreeNode second = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");

  auto view = NewTreeView();
  SidebarTreeView* const tree_view = view.get();
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  widget->SetContentsView(std::move(view));
  widget->Show();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {first, second}));

  for (const auto density : {appearance::SidebarDensity::kCompact,
                             appearance::SidebarDensity::kComfortable}) {
    const int row_height =
        appearance::GetSidebarDensityMetrics(density).row_height;
    appearance::SetSidebarDensityForView(tree_view, density);
    tree_view->OnSidebarDensityChanged();
    tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 200));

    SidebarTreeView::DropIndicator indicator;
    indicator.source_node_id = first.id;
    indicator.target_node_id = second.id;
    indicator.target_bounds = gfx::Rect(0, row_height, 240, row_height);
    indicator.position = SidebarTreeController::DropPosition::kBefore;
    indicator.operation = SidebarTreeController::DropOperation::kMove;
    tree_view->SetDropIndicatorForTesting(indicator);
    tree_view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 200));

    ASSERT_TRUE(tree_view->drop_ghost_visible_for_testing());
    EXPECT_EQ(row_height, tree_view->drop_ghost_bounds_for_testing().height());
    EXPECT_EQ(2 * row_height,
              tree_view->GetMaterializedRowForTesting(second.id)->y());
    EXPECT_EQ(3 * row_height + SidebarTreeView::kRootAppendDropHeight,
              tree_view->GetPreferredSize().height());
  }
}

}  // namespace

}  // namespace ahoi::sidebar
