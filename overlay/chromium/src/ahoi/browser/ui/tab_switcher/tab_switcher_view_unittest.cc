// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/tab_switcher/tab_switcher_view.h"

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::tab_switcher {
namespace {

class TabSwitcherViewTest : public views::ViewsTestBase {
 protected:
  static std::vector<Entry> ManyEntries() {
    std::vector<TabInput> tabs;
    for (int id = 0; id < static_cast<int>(kMaxEntries); ++id) {
      tabs.push_back({.id = id,
                      .title = u"Tab",
                      .url = GURL("https://example.com/" + std::to_string(id)),
                      .saved = true,
                      .last_active = base::TimeTicks() + base::Seconds(id)});
    }
    return BuildEntries(tabs);
  }
};

// The wheel is handled by the existing ScrollView; the view only keeps the
// event from being swallowed by the root when it arrives outside the viewport.
TEST_F(TabSwitcherViewTest, MouseWheelScrollsTheExistingTabList) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  // The controller always passes activate and close; SetEntries binds them.
  auto view = std::make_unique<TabSwitcherView>(
      u"Workspace", nullptr,
      TabSwitcherView::Callbacks{.activate = base::DoNothing(),
                                 .close = base::DoNothing()});
  auto* const switcher = widget->SetContentsView(std::move(view));
  widget->SetBounds(gfx::Rect(0, 0, kPanelWidth, 700));
  widget->Show();

  std::vector<Entry> entries = ManyEntries();
  ASSERT_EQ(kMaxEntries, entries.size());
  std::vector<EntryVisual> visuals(entries.size());
  switcher->SetEntries(std::move(entries), std::move(visuals), 0);
  views::test::RunScheduledLayout(widget.get());

  views::ScrollView* const scroll = switcher->scroll_view_for_testing();
  ASSERT_TRUE(scroll);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            scroll->GetVerticalScrollBarMode());
  ASSERT_TRUE(scroll->contents());
  ASSERT_GT(scroll->contents()->height(), scroll->GetVisibleRect().height());
  const int before = scroll->GetVisibleRect().y();

  // A ui::MouseEvent of type kMousewheel DCHECKs; build the wheel directly.
  const ui::MouseWheelEvent wheel(gfx::Vector2d(0, -120), gfx::PointF(10, 10),
                                  gfx::PointF(10, 10), ui::EventTimeForNow(),
                                  ui::EF_NONE, ui::EF_NONE);
  EXPECT_TRUE(switcher->OnMouseWheel(wheel));
  EXPECT_GT(scroll->GetVisibleRect().y(), before);
}

}  // namespace
}  // namespace ahoi::tab_switcher
