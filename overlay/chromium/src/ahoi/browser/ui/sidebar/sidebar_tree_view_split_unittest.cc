// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_unittest_util.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/paint_info.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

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
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* view = widget->SetContentsView(NewTreeView());
  widget->SetBounds(gfx::Rect(0, 0, 240, 320));
  widget->Show();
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

  const auto paint = [&] {
    view->SynchronizeRowsForTesting(visible);
    SkBitmap bitmap;
    view->Paint(views::PaintInfo::CreateRootPaintInfo(
        ui::CanvasPainter(&bitmap, view->size(), /*scale=*/1.0f,
                          SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
            .context(),
        view->size()));
    return bitmap;
  };
  // Just inside the lower edge of each pane, clear of icons and titles.
  const auto pane_color = [&](const SkBitmap& bitmap, size_t index) {
    const auto* row = view->GetMaterializedRowForTesting(pages[index].id);
    return bitmap.getColor(row->bounds().CenterPoint().x(),
                           row->bounds().bottom() - 7);
  };
  ASSERT_TRUE(controller_->view_model().SetSelectedNode(pages[3].id));
  const SkBitmap resting = paint();
  EXPECT_EQ(pane_color(resting, 0), pane_color(resting, 1));
  EXPECT_LT(SkColorGetA(pane_color(resting, 0)), 0xFFu);
  ASSERT_TRUE(controller_->view_model().SetSelectedNode(pages[1].id));
  const SkBitmap active = paint();
  EXPECT_NE(pane_color(resting, 0), pane_color(active, 0));
  EXPECT_NE(pane_color(active, 0), pane_color(active, 1));

  // A click focuses the list without framing the pane; the keyboard does.
  using Reason = views::FocusManager::FocusChangeReason;
  view->GetFocusManager()->SetFocusedViewWithReason(view,
                                                    Reason::kDirectFocusChange);
  EXPECT_TRUE(gfx::test::AreBitmapsEqual(active, paint()));
  view->GetFocusManager()->ClearFocus();
  view->GetFocusManager()->SetFocusedViewWithReason(view,
                                                    Reason::kFocusTraversal);
  ASSERT_TRUE(view->HasFocus());
  EXPECT_FALSE(gfx::test::AreBitmapsEqual(active, paint()));

  // The title fills its pane until the pointer brings the close button.
  auto* row = view->GetMaterializedRowForTesting(pages[0].id);
  const int resting_width = row->title_bounds_for_testing().width();
  const ui::MouseEvent move(ui::EventType::kMouseMoved, gfx::PointF(),
                            gfx::PointF(), base::TimeTicks(), 0, 0);
  row->OnMouseEntered(move);
  EXPECT_LT(row->title_bounds_for_testing().width(), resting_width);
  row->OnMouseExited(move);
  EXPECT_EQ(row->title_bounds_for_testing().width(), resting_width);
}

}  // namespace ahoi::sidebar
