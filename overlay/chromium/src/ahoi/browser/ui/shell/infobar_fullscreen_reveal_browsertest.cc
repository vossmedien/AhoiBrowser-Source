// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/infobars/simple_alert_infobar_creator.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/infobars/infobar_container_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar_delegate.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(IS_MAC)

// Issue #103, since #113: full screen keeps the window's floating row inside
// the browser window (no immersive overlay), and the infobar of the browser
// view starts below the revealed row, as in the window.
class InfobarFullscreenRevealTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {
 protected:
  BrowserView& browser_view() {
    return *BrowserView::GetBrowserViewForBrowser(browser());
  }

  void ShowInfobar() {
    CreateSimpleAlertInfoBar(
        infobars::ContentInfoBarManager::FromWebContents(
            browser()->GetTabStripModel()->GetActiveWebContents()),
        infobars::InfoBarDelegate::TEST_INFOBAR, nullptr, u"Issue 103",
        /*auto_expire=*/false, /*should_animate=*/false);
  }

  int InfobarTopInScreen() {
    return browser_view().infobar_container()->GetBoundsInScreen().y();
  }

  int NavigationBottomInScreen() {
    return browser_view().top_container()->GetBoundsInScreen().bottom();
  }

  bool InfobarClearsNavigation() {
    return browser_view().infobar_container()->height() > 0 &&
           InfobarTopInScreen() >= NavigationBottomInScreen();
  }
};

IN_PROC_BROWSER_TEST_F(InfobarFullscreenRevealTest,
                       InfobarStaysBelowTheShownRowInFullscreen) {
  // The row stays shown, so its bottom edge is where the infobar must start.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      ahoi::appearance::kFloatingNavigationAutoHideEnabledPref, false);
  ShowInfobar();
  ASSERT_TRUE(base::test::RunUntil([&]() { return InfobarClearsNavigation(); }));
  const int window_gap = InfobarTopInScreen() - NavigationBottomInScreen();

  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_TRUE(browser_view().IsFullscreen());
  EXPECT_FALSE(browser_view().overlay_widget());
  ASSERT_EQ(browser_view().GetWidget(),
            browser_view().top_container()->GetWidget());
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return browser_view().top_container()->GetVisible() &&
           InfobarClearsNavigation() &&
           InfobarTopInScreen() - NavigationBottomInScreen() == window_gap;
  })) << "infobar top " << InfobarTopInScreen() << ", navigation bottom "
      << NavigationBottomInScreen() << ", gap in the window " << window_gap;

  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  EXPECT_FALSE(browser_view().IsFullscreen());
}

#endif  // BUILDFLAG(IS_MAC)
