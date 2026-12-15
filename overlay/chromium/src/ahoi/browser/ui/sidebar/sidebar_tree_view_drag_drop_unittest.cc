// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::sidebar {

namespace {

TEST_F(SidebarTreeViewTest, TemporaryTabDropSavesInsideFolder) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode folder =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kFolder,
               u"Project", "a");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  delegate_.can_save_temporary = true;
  delegate_.save_temporary_succeeds = true;

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  ui::OSExchangeData drag_data;
  base::Pickle pickle;
  pickle.WriteInt(77);
  drag_data.SetPickledData(drag::RuntimeSidebarTabDragFormat(), pickle);
  const gfx::PointF inside_point(120, SidebarTreeRowView::kRowHeight / 2);
  ui::DropTargetEvent drop_event(drag_data, inside_point, inside_point,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kNone;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_operation);
  ASSERT_EQ(1u, delegate_.saved_temporary_tabs.size());
  EXPECT_EQ(77, delegate_.saved_temporary_tabs.front().first);
  EXPECT_EQ(folder.id,
            delegate_.saved_temporary_tabs.front().second.target_node_id);
  EXPECT_EQ(SidebarTreeController::DropPosition::kInside,
            delegate_.saved_temporary_tabs.front().second.position);
}

TEST_F(SidebarTreeViewTest, TemporaryTabOnSavedTabUsesSplitTarget) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode target =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Target", "a");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(target));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  delegate_.can_split_temporary = true;
  delegate_.split_temporary_succeeds = true;

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  ui::OSExchangeData drag_data;
  base::Pickle pickle;
  pickle.WriteInt(91);
  drag_data.SetPickledData(drag::RuntimeSidebarTabDragFormat(), pickle);
  const gfx::PointF inside_point(120, SidebarTreeRowView::kRowHeight / 2);
  ui::DropTargetEvent drop_event(drag_data, inside_point, inside_point,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kNone;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_operation);
  ASSERT_EQ(1u, delegate_.split_temporary_requests.size());
  EXPECT_EQ(91, delegate_.split_temporary_requests.front().first);
  EXPECT_EQ(target.id, delegate_.split_temporary_requests.front().second);
}

TEST_F(SidebarTreeViewTest, SavedSplitPaneDropReordersTargetedGridSegment) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode first =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"First", "a");
  tab_tree::TreeNode second =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Second", "b");
  tab_tree::TreeNode third =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Third", "c");
  tab_tree::TreeNode fourth =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Fourth", "d");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(first));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(second));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(third));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(fourth));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  delegate_.split_groups = {{first.id, second.id, third.id, fourth.id}};
  const auto split_visual_data = split_tabs::SplitTabVisualData::ForFourPane(
      split_tabs::SplitTabLayout::kStacked);
  delegate_.split_visual_data = split_visual_data;
  delegate_.can_reorder_split = true;
  delegate_.reorder_split_succeeds = true;

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  // Derive the fourth pane's center from the production layout so this remains
  // valid when the minimum readable split-row height changes.
  const int split_row_height = GetSplitRowPreferredHeight(
      4, split_visual_data, SidebarTreeRowView::kRowHeight);
  const gfx::Point target_point =
      GetSplitSegmentBounds(gfx::Rect(0, 0, 240, split_row_height), 3, 4,
                            split_visual_data)
          .CenterPoint();
  const auto indicator = view->CalculateDropIndicatorForTesting(
      first.id, target_point, SidebarTreeController::DropOperation::kMove);
  ASSERT_TRUE(indicator.has_value());
  EXPECT_EQ(SidebarTreeView::DropIndicator::Action::kReorderSplitPane,
            indicator->action);
  EXPECT_EQ(fourth.id, indicator->target_node_id);

  SidebarTreeRowView* source_row = view->GetMaterializedRowForTesting(first.id);
  ASSERT_NE(nullptr, source_row);
  ui::OSExchangeData drag_data;
  view->WriteDragDataForView(source_row, gfx::Point(30, 16), &drag_data);
  const gfx::PointF target_point_f(target_point);
  ui::DropTargetEvent drop_event(drag_data, target_point_f, target_point_f,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kNone;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_operation);
  ASSERT_EQ(1u, delegate_.reorder_split_requests.size());
  EXPECT_EQ(std::make_pair(first.id, fourth.id),
            delegate_.reorder_split_requests.front());
}

TEST_F(SidebarTreeViewTest,
       SavedSplitPaneDropOnItsOwnGridEdgeExtractsThatPane) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode first =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"First", "a");
  tab_tree::TreeNode second =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Second", "b");
  tab_tree::TreeNode third =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Third", "c");
  tab_tree::TreeNode fourth =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Fourth", "d");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(first));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(second));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(third));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(fourth));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  delegate_.split_groups = {{first.id, second.id, third.id, fourth.id}};
  delegate_.split_visual_data = split_tabs::SplitTabVisualData::ForFourPane(
      split_tabs::SplitTabLayout::kSideBySide);
  delegate_.can_extract_saved_split = true;
  delegate_.extract_saved_split_succeeds = true;

  auto view = NewTreeView();
  const int split_height = GetSplitRowPreferredHeight(
      4, *delegate_.split_visual_data, SidebarTreeRowView::kRowHeight);
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, split_height));
  SidebarTreeRowView* source_row =
      view->GetMaterializedRowForTesting(fourth.id);
  ASSERT_NE(nullptr, source_row);

  // The fourth pane starts on the second visual row. Its own top edge is a
  // detach target; calculating against the outer split row would incorrectly
  // classify this same point as an inside/reorder drop.
  const gfx::Point detach_point(source_row->bounds().CenterPoint().x(),
                                source_row->y() + 1);
  const auto indicator = view->CalculateDropIndicatorForTesting(
      fourth.id, detach_point, SidebarTreeController::DropOperation::kMove);
  ASSERT_TRUE(indicator.has_value());
  EXPECT_EQ(fourth.id, indicator->target_node_id);
  EXPECT_EQ(SidebarTreeController::DropPosition::kBefore, indicator->position);
  EXPECT_EQ(SidebarTreeView::DropIndicator::Action::kExtractSplitPane,
            indicator->action);

  ui::OSExchangeData drag_data;
  view->WriteDragDataForView(source_row, gfx::Point(30, 1), &drag_data);
  const gfx::PointF detach_point_f(detach_point);
  ui::DropTargetEvent drop_event(drag_data, detach_point_f, detach_point_f,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kNone;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);

  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_operation);
  EXPECT_TRUE(delegate_.reorder_split_requests.empty());
  ASSERT_EQ(1u, delegate_.extracted_split_requests.size());
  EXPECT_EQ(fourth.id, delegate_.extracted_split_requests.front());
}

TEST_F(SidebarTreeViewTest,
       SavedSplitPaneDropOnOrdinaryTargetMovesOnlyExtractedPane) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode source =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Source", "a");
  tab_tree::TreeNode sibling =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Sibling", "b");
  tab_tree::TreeNode folder = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kFolder, u"Folder", "c");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(source));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(sibling));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  delegate_.split_groups = {{source.id, sibling.id}};
  delegate_.can_extract_saved_split = true;
  delegate_.extract_saved_split_succeeds = true;

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));
  SidebarTreeRowView* source_row =
      view->GetMaterializedRowForTesting(source.id);
  ASSERT_NE(nullptr, source_row);
  ui::OSExchangeData drag_data;
  view->WriteDragDataForView(source_row, gfx::Point(30, 16), &drag_data);
  const gfx::PointF folder_center(
      120, SidebarTreeRowView::kRowHeight + SidebarTreeRowView::kRowHeight / 2);
  ui::DropTargetEvent drop_event(drag_data, folder_center, folder_center,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kNone;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);

  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_operation);
  ASSERT_EQ(1u, delegate_.extracted_split_requests.size());
  EXPECT_EQ(source.id, delegate_.extracted_split_requests.front());
  tab_tree::TreeNode moved_source;
  tab_tree::TreeNode untouched_sibling;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(source.id, &moved_source));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(sibling.id, &untouched_sibling));
  EXPECT_EQ(folder.id, moved_source.parent_id);
  EXPECT_FALSE(untouched_sibling.parent_id.has_value());
}

TEST_F(SidebarTreeViewTest,
       FailedSavedSplitExtractionRollsBackOrdinaryTargetMove) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode source =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Source", "a");
  tab_tree::TreeNode sibling =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Sibling", "b");
  tab_tree::TreeNode folder = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kFolder, u"Folder", "c");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(source));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(sibling));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  // Compare with the stored rows: saving a page also initializes its Home.
  for (tab_tree::TreeNode* node : {&source, &sibling, &folder}) {
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
              store_.GetNode(node->id, node));
  }
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  ASSERT_TRUE(controller_->SelectNode(sibling.id));
  delegate_.split_groups = {{source.id, sibling.id}};
  delegate_.can_extract_saved_split = true;
  delegate_.extract_saved_split_succeeds = false;

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));
  SidebarTreeRowView* source_row =
      view->GetMaterializedRowForTesting(source.id);
  ASSERT_NE(nullptr, source_row);
  ui::OSExchangeData drag_data;
  view->WriteDragDataForView(source_row, gfx::Point(30, 16), &drag_data);
  const gfx::PointF folder_center(
      120, SidebarTreeRowView::kRowHeight + SidebarTreeRowView::kRowHeight / 2);
  ui::DropTargetEvent drop_event(drag_data, folder_center, folder_center,
                                 ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kMove),
            view->OnDragUpdated(drop_event));
  views::View::DropCallback drop_callback = view->GetDropCallback(drop_event);
  ASSERT_TRUE(drop_callback);
  ui::mojom::DragOperation output_operation = ui::mojom::DragOperation::kMove;
  std::move(drop_callback)
      .Run(drop_event, output_operation,
           /*drag_image_layer_owner=*/nullptr);

  EXPECT_EQ(ui::mojom::DragOperation::kNone, output_operation);
  ASSERT_EQ(1u, delegate_.extracted_split_requests.size());
  EXPECT_EQ(source.id, delegate_.extracted_split_requests.front());
  tab_tree::TreeNode restored_source;
  tab_tree::TreeNode untouched_sibling;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(source.id, &restored_source));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetNode(sibling.id, &untouched_sibling));
  EXPECT_EQ(source, restored_source);
  EXPECT_FALSE(untouched_sibling.parent_id.has_value());
  EXPECT_EQ(sibling.id, controller_->view_model().selected_node_id());
  std::vector<tab_tree::TreeNode> folder_children;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetChildren(workspace.id, folder.id, &folder_children));
  EXPECT_TRUE(folder_children.empty());
  std::vector<tab_tree::TreeNode> root_children;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.GetChildren(workspace.id, std::nullopt, &root_children));
  EXPECT_EQ((std::vector<tab_tree::TreeNode>{source, sibling, folder}),
            root_children);
}

}  // namespace

}  // namespace ahoi::sidebar
