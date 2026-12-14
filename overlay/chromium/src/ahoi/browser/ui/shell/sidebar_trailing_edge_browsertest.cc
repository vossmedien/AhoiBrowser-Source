// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #59 criterion 2: "Seitenleiste rechts" takes effect at once in every
// window of the Profile, survives a restart through the Profile preference,
// and mirrors the docked reservation, the floating card and the resize grip.

#include <utility>

#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/resize_area_delegate.h"
#include "ui/views/view_class_properties.h"

namespace {

using ahoi::appearance::SidebarPosition;
using Mode = ahoi::sidebar::SidebarPresentationMode;

VerticalTabStripRegionView* RegionOf(BrowserWindowInterface* browser) {
  return BrowserView::GetBrowserViewForBrowser(browser)
      ->vertical_tab_strip_region_view_for_testing();
}

// Lays out `browser` and returns the region and content card bounds in
// BrowserView coordinates.
std::pair<gfx::Rect, gfx::Rect> LayOut(BrowserWindowInterface* browser) {
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser);
  browser_view->DeprecatedLayoutImmediately();
  return {RegionOf(browser)->bounds(),
          browser_view->multi_contents_view()->bounds()};
}

}  // namespace

class AhoiSidebarTrailingEdgeBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {
 protected:
  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  void SetUpOnMainThread() override {
    VerticalTabsBrowserTestMixin<InProcessBrowserTest>::SetUpOnMainThread();
    ASSERT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())
                    ->SetAhoiSidebarPresentationMode(Mode::kDocked));
    // Let the docked reveal settle so every extent is the full width.
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return !RegionOf(browser())->IsAhoiSidebarPresentationAnimating();
    }));
  }
};

IN_PROC_BROWSER_TEST_F(AhoiSidebarTrailingEdgeBrowserTest,
                       PreferenceMovesTheDockedSidebarInEveryWindow) {
  ASSERT_FALSE(RegionOf(browser())->IsAhoiSidebarOnTrailingEdge());
  const auto [left_region, left_card] = LayOut(browser());
  EXPECT_EQ(0, left_region.x());
  EXPECT_LE(left_region.right(), left_card.x());

  ASSERT_TRUE(
      ahoi::appearance::SetSidebarPosition(*prefs(), SidebarPosition::kRight));
  // The open window follows the preference without a restart.
  EXPECT_TRUE(RegionOf(browser())->IsAhoiSidebarOnTrailingEdge());
  const int window_width =
      BrowserView::GetBrowserViewForBrowser(browser())->width();
  const auto [right_region, right_card] = LayOut(browser());
  EXPECT_EQ(window_width, right_region.right());
  EXPECT_EQ(left_region.width(), right_region.width());
  // The content card keeps its outer inset at the leading edge and its
  // sidebar gutter towards the sidebar.
  EXPECT_EQ(ahoi::visual_style::kContentCardInset, right_card.x());
  EXPECT_EQ(right_region.x() - ahoi::visual_style::kContentCardInset,
            right_card.right());
  EXPECT_EQ(left_card.width(), right_card.width());
  // The resize grip faces the page.
  EXPECT_EQ(0, RegionOf(browser())->resize_area_for_testing()->x());

  // A window opened later reads the stored position, as after a restart.
  BrowserWindowInterface* const second =
      CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(second);
  EXPECT_TRUE(RegionOf(second)->IsAhoiSidebarOnTrailingEdge());

  ASSERT_TRUE(
      ahoi::appearance::SetSidebarPosition(*prefs(), SidebarPosition::kLeft));
  EXPECT_FALSE(RegionOf(browser())->IsAhoiSidebarOnTrailingEdge());
  EXPECT_FALSE(RegionOf(second)->IsAhoiSidebarOnTrailingEdge());
  EXPECT_EQ(left_region, LayOut(browser()).first);
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarTrailingEdgeBrowserTest,
                       DraggingTheGripTowardsThePageWidensIt) {
  ASSERT_TRUE(
      ahoi::appearance::SetSidebarPosition(*prefs(), SidebarPosition::kRight));
  VerticalTabStripRegionView* const region = RegionOf(browser());
  const int initial_width = region->GetPreferredSize().width();
  ASSERT_LE(initial_width + 60, ahoi::visual_style::kSidebarWidthMaximum);

  // ResizeArea reports pointer travel; moving left widens a right sidebar.
  static_cast<views::ResizeAreaDelegate*>(region)->OnResize(
      -60, /*done_resizing=*/true);
  EXPECT_EQ(initial_width + 60, region->GetPreferredSize().width());
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarTrailingEdgeBrowserTest,
                       FloatingCardKeepsItsWindowEdgeInsetOnTheRight) {
  ASSERT_TRUE(
      ahoi::appearance::SetSidebarPosition(*prefs(), SidebarPosition::kRight));
  ASSERT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())
                  ->SetAhoiSidebarPresentationMode(Mode::kFloating));
  const gfx::Insets* const margins =
      RegionOf(browser())->ahoi_sidebar_tree_view()->GetProperty(
          views::kMarginsKey);
  ASSERT_TRUE(margins);
  EXPECT_EQ(ahoi::visual_style::kFloatingSidebarTrailingInset, margins->left());
  EXPECT_EQ(ahoi::visual_style::kFloatingSidebarLeadingInset, margins->right());
  // A floating card is an overlay: the page keeps its full width.
  const auto [region_bounds, card] = LayOut(browser());
  EXPECT_EQ(BrowserView::GetBrowserViewForBrowser(browser())->width(),
            region_bounds.right());
  EXPECT_GT(card.right(), region_bounds.x());
}
