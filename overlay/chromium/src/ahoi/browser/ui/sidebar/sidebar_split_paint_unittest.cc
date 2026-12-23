// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_split_paint.h"

#include <memory>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

constexpr gfx::Rect kRow(0, 0, 242, 42);
constexpr gfx::Rect kLeft(0, 0, 120, 42);
constexpr gfx::Rect kRight(122, 0, 120, 42);

class SidebarSplitPaintTest : public views::ViewsTestBase {
 public:
  SkBitmap Paint(const views::View& view, bool left, bool right) {
    gfx::Canvas canvas(kRow.size(), 1.0f, /*is_opaque=*/false);
    PaintSidebarSplitSurface(&canvas, view,
                             GetSidebarSplitSurfaceBounds(view, kRow),
                             {{kLeft, left}, {kRight, right}});
    return canvas.GetBitmap();
  }
};

TEST_F(SidebarSplitPaintTest, RestingSplitIsOneCalmSurface) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  const auto* view = widget->SetContentsView(std::make_unique<views::View>());
  const SkBitmap bitmap = Paint(*view, false, false);
  const SkColor fill = bitmap.getColor(60, 21);
  EXPECT_NE(0u, SkColorGetA(fill));
  EXPECT_EQ(fill, bitmap.getColor(180, 21));
  // No outline: the edge has the same tone as the middle.
  EXPECT_EQ(fill, bitmap.getColor(60, 3));
  // The hairline is centred and leaves the edges alone.
  EXPECT_NE(fill, bitmap.getColor(121, 21));
  EXPECT_EQ(fill, bitmap.getColor(121, 6));
  EXPECT_EQ(fill, bitmap.getColor(121, 36));
}

TEST_F(SidebarSplitPaintTest, ActivePaneIsRaisedWithoutDivider) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  const auto* view = widget->SetContentsView(std::make_unique<views::View>());
  const SkBitmap bitmap = Paint(*view, false, true);
  const SkColor group = bitmap.getColor(60, 21);
  EXPECT_NE(group, bitmap.getColor(180, 21));
  EXPECT_EQ(group, bitmap.getColor(121, 21));
  // Mirrored when the other pane is used.
  const SkBitmap other = Paint(*view, true, false);
  EXPECT_EQ(bitmap.getColor(180, 21), other.getColor(60, 21));
  EXPECT_EQ(group, other.getColor(180, 21));
}

TEST_F(SidebarSplitPaintTest, PaneStaysInsideTheSharedSurface) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  const auto* view = widget->SetContentsView(std::make_unique<views::View>());
  const gfx::RectF surface = GetSidebarSplitSurfaceBounds(*view, kRow);
  for (const gfx::Rect& pane : {kLeft, kRight}) {
    const gfx::RectF cell = GetSidebarSplitPaneBounds(surface, pane);
    EXPECT_TRUE(surface.Contains(cell));
    EXPECT_FALSE(cell.IsEmpty());
  }
}

}  // namespace
}  // namespace ahoi::sidebar
