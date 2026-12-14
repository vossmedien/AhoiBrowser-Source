// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #106 K2: the sidebar revealed at the window edge while it is hidden
// must never lie under the macOS window controls in a window; full screen
// keeps the window's layout (#113).

#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"

namespace {

using Mode = ahoi::sidebar::SidebarPresentationMode;

}  // namespace

class AhoiSidebarWindowControlsBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {
 protected:
  BrowserView& browser_view() {
    return *BrowserView::GetBrowserViewForBrowser(browser());
  }
  VerticalTabStripRegionView* region() {
    return browser_view().vertical_tab_strip_region_view_for_testing();
  }
  views::View* sidebar() { return region()->ahoi_sidebar_tree_view(); }

  int SidebarTopMargin() {
    const gfx::Insets* const margins =
        sidebar()->GetProperty(views::kMarginsKey);
    return margins ? margins->top() : -1;
  }

  // Hides the sidebar and reveals it at the window edge, as the pointer does.
  void RevealHiddenSidebar() {
    ASSERT_TRUE(browser_view().SetAhoiSidebarPresentationMode(Mode::kHidden));
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !sidebar()->GetVisible(); }));
    region()->SetAhoiSidebarEdgeRevealed(true);
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return sidebar()->GetVisible(); }));
    browser_view().DeprecatedLayoutImmediately();
  }
};

// In a window the controls sit in the titlebar band the docked sidebar
// reserves. The revealed card and the floating card start below it; their
// caption ends at their top edge, so the band above still drags the window.
IN_PROC_BROWSER_TEST_F(AhoiSidebarWindowControlsBrowserTest,
                       RevealedCardStartsBelowWindowControls) {
  ASSERT_TRUE(browser_view().IsAhoiBrowserSurface());
  ASSERT_FALSE(browser_view().IsFullscreen());
  ASSERT_NO_FATAL_FAILURE(RevealHiddenSidebar());
  EXPECT_GE(SidebarTopMargin(), ahoi::visual_style::kSidebarTitlebarHeight);
  gfx::Point above_card(sidebar()->bounds().CenterPoint().x(),
                        sidebar()->y() - 1);
  views::View::ConvertPointToTarget(sidebar()->parent(), region(),
                                    &above_card);
  EXPECT_TRUE(region()->IsPositionInWindowCaption(above_card));

  ASSERT_TRUE(browser_view().SetAhoiSidebarPresentationMode(Mode::kFloating));
  browser_view().DeprecatedLayoutImmediately();
  EXPECT_GE(SidebarTopMargin(), ahoi::visual_style::kSidebarTitlebarHeight);

  // At the trailing edge no window control is near; the card keeps its
  // compact outer inset there.
  ASSERT_TRUE(ahoi::appearance::SetSidebarPosition(
      *browser()->GetProfile()->GetPrefs(),
      ahoi::appearance::SidebarPosition::kRight));
  browser_view().DeprecatedLayoutImmediately();
  EXPECT_EQ(ahoi::visual_style::kFloatingSidebarOuterInset,
            SidebarTopMargin());
}

#if BUILDFLAG(IS_MAC)

// Full screen keeps the window's layout (#113): no window controls and no
// immersive overlay; the card revealed at the edge stays inside the browser
// window, below the top of the screen, and the floating row can still
// slide in above it.
IN_PROC_BROWSER_TEST_F(AhoiSidebarWindowControlsBrowserTest,
                       RevealedCardKeepsTheWindowLayoutInFullscreen) {
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_TRUE(browser_view().IsFullscreen());
  EXPECT_FALSE(browser_view().overlay_widget());
  ASSERT_NO_FATAL_FAILURE(RevealHiddenSidebar());
  EXPECT_TRUE(region()->IsAhoiSidebarEdgeRevealed());
  EXPECT_EQ(browser_view().GetWidget(), sidebar()->GetWidget());
  EXPECT_GE(sidebar()->GetBoundsInScreen().y(),
            browser_view().GetBoundsInScreen().y());
  EXPECT_GE(SidebarTopMargin(), 0);

  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  EXPECT_FALSE(browser_view().IsFullscreen());
}

#endif  // BUILDFLAG(IS_MAC)
