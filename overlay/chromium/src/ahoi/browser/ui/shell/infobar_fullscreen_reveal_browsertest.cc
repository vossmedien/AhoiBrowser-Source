// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/infobars/confirm_infobar_creation_allowlist.h"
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
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/transform.h"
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
        ConfirmInfoBarCreationAllowlist::GetPassKeyForTesting(),
        infobars::ContentInfoBarManager::FromWebContents(
            browser()->GetTabStripModel()->GetActiveWebContents()),
        infobars::InfoBarDelegate::TEST_INFOBAR, nullptr, u"Issue 103",
        /*auto_expire=*/false, /*should_animate=*/false);
  }

  int InfobarTopInScreen() {
    return browser_view().infobar_container()->GetBoundsInScreen().y();
  }

  // The bottom edge of the row itself. With the row shown the top container
  // reaches kNavigationSurfaceShadowBottomExtent further down so the row's
  // shadow can fade out (#107, patch 0272); that room takes no events and the
  // infobar starts below the row, not below the room. Browser full screen
  // keeps the floating layout (#113: GetBrowserWindowState() reports
  // kMaximized), so the room stays there too.
  int NavigationBottomInScreen() {
    return browser_view().top_container()->GetBoundsInScreen().bottom() -
           ahoi::visual_style::kNavigationSurfaceShadowBottomExtent;
  }

  bool InfobarClearsNavigation() {
    // Screen bounds include the reveal translation. Compare both layouts
    // only once the row has reached its resting position.
    auto* const top = browser_view().top_container();
    return top->GetVisible() && top->layer() &&
           top->layer()->opacity() == 1.0f &&
           top->layer()->transform().IsIdentity() &&
           browser_view().infobar_container()->height() > 0 &&
           InfobarTopInScreen() >= NavigationBottomInScreen();
  }
};

IN_PROC_BROWSER_TEST_F(InfobarFullscreenRevealTest,
                       InfobarStaysBelowTheShownRowInFullscreen) {
  // The row stays shown, so its bottom edge is where the infobar must start.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      ahoi::appearance::kFloatingNavigationAutoHideEnabledPref, false);
  ShowInfobar();
  ASSERT_TRUE(base::test::RunUntil([&]() { return InfobarClearsNavigation(); }))
      << "infobar height " << browser_view().infobar_container()->height()
      << ", top " << InfobarTopInScreen() << ", navigation bottom "
      << NavigationBottomInScreen();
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
