// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

class SidebarTabTitleLabelTest : public views::ViewsTestBase {};

TEST_F(SidebarTabTitleLabelTest,
       SplitBoundsStopBeforeTrailingAndBottomDivider) {
  const gfx::Rect pane_bounds(0, 0, 120, 30);
  const gfx::Rect requested_bounds(30, 0, 140, 40);

  const gfx::Rect clipped = GetDividerSafeSidebarTitleBounds(
      requested_bounds, pane_bounds, /*has_split_separator=*/true);

  EXPECT_EQ(gfx::Rect(30, 1, 89, 28), clipped);
  EXPECT_LT(clipped.right(), pane_bounds.right());
  EXPECT_LT(clipped.bottom(), pane_bounds.bottom());
}

TEST_F(SidebarTabTitleLabelTest, SplitDropHalfIsARealPaintClip) {
  SidebarTabTitleLabel label;
  label.SetText(
      u"A deliberately long tab title that must end before the divider");
  const gfx::Rect leading_half(0, 0, 120, 40);
  label.SetDividerSafeBounds(gfx::Rect(30, 0, 190, 40), leading_half,
                             /*has_split_separator=*/true);

  EXPECT_EQ(gfx::Rect(30, 1, 89, 38), label.bounds());
  EXPECT_EQ(label.GetLocalBounds(), label.paint_clip_bounds_for_testing());
  EXPECT_LT(label.bounds().right(), leading_half.right());
  EXPECT_LT(label.bounds().bottom(), leading_half.bottom());
  const std::u16string_view display_text = label.GetDisplayTextForTesting();
  ASSERT_FALSE(display_text.empty());
  EXPECT_NE(label.GetText(), display_text);
  EXPECT_EQ(u'\u2026', display_text.back());
}

TEST_F(SidebarTabTitleLabelTest, OrdinaryRowKeepsItsFullRequestedBounds) {
  const gfx::Rect pane_bounds(0, 0, 240, 40);
  EXPECT_EQ(
      gfx::Rect(30, 0, 180, 40),
      GetDividerSafeSidebarTitleBounds(gfx::Rect(30, 0, 180, 40), pane_bounds,
                                       /*has_split_separator=*/false));
}

// #138: hovering a folder or a link and the host refreshes that follow
// (recent-links favicons, preview thumbnails) re-synchronize every visible
// row. The titles of all other rows must stay as they are: no hidden label,
// no changed text and no repaint.
TEST_F(SidebarTreeViewTest, HoverLeavesOtherRowTitlesUnpainted) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode folder =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kFolder,
               u"Project", "a");
  const tab_tree::TreeNode link =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Issue tracker", "b");
  const tab_tree::TreeNode other =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Release notes", "c");

  auto view = NewTreeView();
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(
      std::nullopt, {folder, link, other}));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));

  SidebarTreeRowView* folder_row = view->GetMaterializedRowForTesting(folder.id);
  SidebarTreeRowView* link_row = view->GetMaterializedRowForTesting(link.id);
  SidebarTreeRowView* other_row = view->GetMaterializedRowForTesting(other.id);
  ASSERT_TRUE(folder_row && link_row && other_row);

  const gfx::Point point(8, SidebarTreeRowView::kRowHeight / 2);
  for (SidebarTreeRowView* hovered : {folder_row, link_row}) {
    SidebarTreeRowView* const unhovered =
        hovered == folder_row ? link_row : folder_row;
    const size_t unhovered_paints = unhovered->paint_requests_for_testing();
    const size_t other_paints = other_row->paint_requests_for_testing();
    const size_t hovered_paints = hovered->paint_requests_for_testing();

    hovered->OnMouseEntered(ui::MouseEvent(
        ui::EventType::kMouseEntered, point, point, base::TimeTicks::Now(),
        ui::EF_NONE, ui::EF_NONE));
    view->OnRuntimePresentationChanged();
    view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 160));
    hovered->OnMouseExited(ui::MouseEvent(
        ui::EventType::kMouseExited, point, point, base::TimeTicks::Now(),
        ui::EF_NONE, ui::EF_NONE));
    view->OnRuntimePresentationChanged();

    // Only the hovered row repaints its own surface.
    EXPECT_GT(hovered->paint_requests_for_testing(), hovered_paints);
    EXPECT_EQ(unhovered_paints, unhovered->paint_requests_for_testing());
    EXPECT_EQ(other_paints, other_row->paint_requests_for_testing());
    EXPECT_EQ(unhovered, view->GetMaterializedRowForTesting(
                             unhovered->node_id()));
    EXPECT_EQ(other_row, view->GetMaterializedRowForTesting(other.id));
    EXPECT_TRUE(unhovered->title_visible_for_testing());
    EXPECT_TRUE(other_row->title_visible_for_testing());
  }
  EXPECT_EQ(u"Project", folder_row->title());
  EXPECT_EQ(u"Issue tracker", link_row->title());
  EXPECT_EQ(u"Release notes", other_row->title());
}

// A real presentation change still repaints exactly the affected row.
TEST_F(SidebarTreeViewTest, ChangedRowStateStillRepaintsOnlyThatRow) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode first =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"First", "a");
  const tab_tree::TreeNode second =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Second", "b");

  auto view = NewTreeView();
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(
      controller_->view_model().ReplaceChildren(std::nullopt, {first, second}));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));
  SidebarTreeRowView* first_row = view->GetMaterializedRowForTesting(first.id);
  SidebarTreeRowView* second_row =
      view->GetMaterializedRowForTesting(second.id);
  ASSERT_TRUE(first_row && second_row);
  const size_t first_paints = first_row->paint_requests_for_testing();
  const size_t second_paints = second_row->paint_requests_for_testing();

  ASSERT_TRUE(controller_->SelectNode(first.id));
  view->OnRuntimePresentationChanged();

  EXPECT_GT(first_row->paint_requests_for_testing(), first_paints);
  EXPECT_EQ(second_paints, second_row->paint_requests_for_testing());
}

// Records every paint invalidation that reaches the tree's parent, i.e. both
// tree-wide paints and the bubbled-up paints of individual rows.
class PaintRecordingParent : public views::View {
 public:
  std::vector<gfx::Rect> scheduled_paints;

 protected:
  void OnDidSchedulePaint(const gfx::Rect& rect) override {
    scheduled_paints.push_back(rect);
  }
};

// #138: the host's runtime refresh after a hover runs OnSplitGroupsChanged()
// and OnRuntimePresentationChanged(). Neither may invalidate the area of
// other rows while the split groups are unchanged.
TEST_F(SidebarTreeViewTest, HoverRefreshDoesNotRepaintOtherRowTitles) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode folder =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kFolder,
               u"Project", "a");
  const tab_tree::TreeNode link =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Issue tracker", "b");
  const tab_tree::TreeNode other =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Release notes", "c");

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  auto* recorder =
      widget->SetContentsView(std::make_unique<PaintRecordingParent>());
  SidebarTreeView* tree = recorder->AddChildView(NewTreeView());
  tree->SetBoundsRect(gfx::Rect(0, 0, 240, 320));
  widget->Show();
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(
      std::nullopt, {folder, link, other}));
  tree->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 320));
  views::test::RunScheduledLayout(widget.get());

  SidebarTreeRowView* folder_row = tree->GetMaterializedRowForTesting(folder.id);
  SidebarTreeRowView* link_row = tree->GetMaterializedRowForTesting(link.id);
  SidebarTreeRowView* other_row = tree->GetMaterializedRowForTesting(other.id);
  ASSERT_TRUE(folder_row && link_row && other_row);

  const gfx::Point point(8, SidebarTreeRowView::kRowHeight / 2);
  for (SidebarTreeRowView* hovered : {folder_row, link_row}) {
    hovered->OnMouseEntered(ui::MouseEvent(
        ui::EventType::kMouseEntered, point, point, base::TimeTicks::Now(),
        ui::EF_NONE, ui::EF_NONE));
    recorder->scheduled_paints.clear();

    tree->OnSplitGroupsChanged();
    tree->OnRuntimePresentationChanged();
    views::test::RunScheduledLayout(widget.get());

    for (SidebarTreeRowView* row : {folder_row, link_row, other_row}) {
      if (row == hovered) {
        continue;
      }
      const gfx::Rect row_area = views::View::ConvertRectToTarget(
          row, recorder, row->GetLocalBounds());
      for (const gfx::Rect& paint : recorder->scheduled_paints) {
        EXPECT_FALSE(paint.Intersects(row_area))
            << "repainted another row at " << paint.ToString();
      }
      EXPECT_TRUE(row->title_visible_for_testing());
    }
    hovered->OnMouseExited(ui::MouseEvent(
        ui::EventType::kMouseExited, point, point, base::TimeTicks::Now(),
        ui::EF_NONE, ui::EF_NONE));
  }

  // A real split change still repaints the whole tree for its shared surface.
  delegate_.split_groups = {{link.id, other.id}};
  recorder->scheduled_paints.clear();
  tree->OnSplitGroupsChanged();
  EXPECT_TRUE(std::ranges::any_of(
      recorder->scheduled_paints,
      [&](const gfx::Rect& paint) { return paint.Contains(tree->bounds()); }));
}

}  // namespace
}  // namespace ahoi::sidebar
