// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_NAVIGATION_BAR_TEST_FIXTURE_MAC_H_
#define AHOI_BROWSER_UI_SHELL_NAVIGATION_BAR_TEST_FIXTURE_MAC_H_

#import <AppKit/AppKit.h>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

// Shared by the Command tap browser tests (command_tap_browsertest_mac.mm,
// synthetic AppKit events) and the interactive tests that press the real
// keys (command_tap_interactive_uitest_mac.mm): the floating address bar
// hides over a focused page, as for the user, and the tests read its state.
class AhoiNavigationBarTestBase : public InProcessBrowserTest {
 protected:
  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  bool BarShown() {
    views::View* const top = browser_view()->top_container();
    return top->GetVisible() && top->layer() && top->layer()->opacity() == 1.0f;
  }

  bool BarHidden() { return !browser_view()->top_container()->GetVisible(); }

  void HideTheBar() {
    PrefService* const prefs = browser()->GetProfile()->GetPrefs();
    prefs->SetInteger(
        ahoi::appearance::kFloatingNavigationAutoHideDelayMsPref,
        ahoi::appearance::kMinimumFloatingNavigationAutoHideDelayMs);
    prefs->SetBoolean(ahoi::appearance::kFloatingNavigationAutoHideEnabledPref,
                      true);
    ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));
    browser_view()->GetFocusManager()->ClearFocus();
    ASSERT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
  }

  NSWindow* window() {
    return browser_view()->GetWidget()->GetNativeWindow().GetNativeNSWindow();
  }

  bool AddressFieldFocused() {
    views::View* const focused =
        browser_view()->GetFocusManager()->GetFocusedView();
    LocationBarView* const location_bar = browser_view()->GetLocationBarView();
    return focused && location_bar && location_bar->Contains(focused);
  }
};

#endif  // AHOI_BROWSER_UI_SHELL_NAVIGATION_BAR_TEST_FIXTURE_MAC_H_
