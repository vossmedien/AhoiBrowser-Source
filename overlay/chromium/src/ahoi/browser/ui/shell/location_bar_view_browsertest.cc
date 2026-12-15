// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Ahoi's LocationBarView changes: the copy-URL tooltip carries no menu
// accelerator and the developer master pref updates the compact buttons live
// (split from floating_browser_view_browsertest.cc, source line budget).

#include <string>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/view.h"

namespace {

constexpr char kAhoiToolkitEnabledPref[] = "ahoi.developer_toolkit.enabled";
constexpr char kAhoiShowCookieButtonPref[] =
    "ahoi.developer_toolbar.show_cookie_button";
constexpr char kAhoiShowCacheButtonPref[] =
    "ahoi.developer_toolbar.show_cache_button";
constexpr char kAhoiShowToolkitButtonPref[] =
    "ahoi.developer_toolbar.show_toolkit_button";

}  // namespace

class LocationBarViewBrowserTest : public InProcessBrowserTest {
 protected:
  LocationBarView* GetLocationBarView() {
    BrowserView* browser_view =
        BrowserView::GetBrowserViewForBrowser(browser());
    return browser_view->GetLocationBarView();
  }
};

IN_PROC_BROWSER_TEST_F(LocationBarViewBrowserTest,
                       AhoiNativeFocusRevealsHiddenEditorBeforeSuggestions) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location_bar = GetLocationBarView();
  auto* omnibox = location_bar->omnibox_view();
  auto* top = browser_view->top_container();
  ASSERT_TRUE(top->layer());

  // The row hides through Ahoi's auto-hide, as for the user: since #122 the
  // reveal follows NavigationSurfaceController's state, so a row hidden by
  // hand behind its back would never be revealed.
  PrefService *const prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(
      ahoi::appearance::kFloatingNavigationAutoHideDelayMsPref,
      ahoi::appearance::kMinimumFloatingNavigationAutoHideDelayMs);
  prefs->SetBoolean(ahoi::appearance::kFloatingNavigationAutoHideEnabledPref,
                    true);
  ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));

  // Exercise both the LocationBar entry point and native callers that bypass
  // it. A hidden/translated ancestor used to reject RequestFocus() while the
  // subsequent zero-suggest request could still open the separate popup.
  for (bool through_location_bar : {true, false}) {
    SCOPED_TRACE(through_location_bar);
    omnibox->GetFocusManager()->ClearFocus();
    ASSERT_TRUE(base::test::RunUntil([&] { return !top->GetVisible(); }));

    if (through_location_bar) {
      location_bar->FocusLocation(true, false);
    } else {
      omnibox->SetFocus(true);
    }
    EXPECT_TRUE(omnibox->HasFocus());
    EXPECT_TRUE(location_bar->IsDrawn());
    // Since #122 the focus lease starts the usual slide-in instead of a jump
    // (NavigationSurfaceController::RevealForOmniboxFocus); the field has
    // focus at once and the row comes to rest when the motion ends.
    EXPECT_TRUE(base::test::RunUntil([&] {
      return top->layer()->opacity() == 1.0f &&
             top->layer()->transform().IsIdentity() &&
             top->GetCanProcessEventsWithinSubtree();
    }));
    omnibox->RevertAll();
  }
}

IN_PROC_BROWSER_TEST_F(LocationBarViewBrowserTest,
                       AhoiCopyUrlTooltipHasNoMenuAccelerator) {
  const std::u16string menu_label = l10n_util::GetStringUTF16(IDS_COPY_URL);
  const std::u16string expected_tooltip = gfx::RemoveAccelerator(menu_label);
  bool found_copy_url_tooltip = false;
  for (views::View* const child : GetLocationBarView()->children()) {
    EXPECT_NE(menu_label, child->GetTooltipText());
    found_copy_url_tooltip |= child->GetTooltipText() == expected_tooltip;
  }
  EXPECT_TRUE(found_copy_url_tooltip);
  EXPECT_EQ(std::u16string::npos, expected_tooltip.find(u'&'));
}

IN_PROC_BROWSER_TEST_F(LocationBarViewBrowserTest,
                       AhoiDeveloperMasterPrefUpdatesButtonsLive) {
  // The site actions name themselves only on an http(s) page; on about:blank
  // their tooltip says the page is unsupported (UpdateAhoiDeveloperButtons).
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  LocationBarView* const location_bar = GetLocationBarView();
  ASSERT_TRUE(location_bar);
  const auto find_button = [location_bar](int tooltip_id) -> views::View* {
    const std::u16string tooltip = l10n_util::GetStringUTF16(tooltip_id);
    for (views::View* const child : location_bar->children()) {
      if (child->GetTooltipText() == tooltip) {
        return child;
      }
    }
    return nullptr;
  };
  views::View* const cookie_button =
      find_button(IDS_AHOI_DEVELOPER_COOKIE_BUTTON_TOOLTIP);
  views::View* const cache_button =
      find_button(IDS_AHOI_DEVELOPER_CACHE_BUTTON_TOOLTIP);
  views::View* const toolkit_button =
      find_button(IDS_AHOI_DEVELOPER_HELPERS_BUTTON_TOOLTIP);
  ASSERT_TRUE(cookie_button);
  ASSERT_TRUE(cache_button);
  ASSERT_TRUE(toolkit_button);

  PrefService* const prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_TRUE(prefs->FindPreference(kAhoiToolkitEnabledPref));
  ASSERT_TRUE(prefs->FindPreference(kAhoiShowCookieButtonPref));
  ASSERT_TRUE(prefs->FindPreference(kAhoiShowCacheButtonPref));
  ASSERT_TRUE(prefs->FindPreference(kAhoiShowToolkitButtonPref));
  prefs->ClearPref(kAhoiShowCookieButtonPref);
  prefs->ClearPref(kAhoiShowCacheButtonPref);
  prefs->ClearPref(kAhoiShowToolkitButtonPref);
  ASSERT_FALSE(prefs->GetBoolean(kAhoiShowCookieButtonPref));
  ASSERT_FALSE(prefs->GetBoolean(kAhoiShowCacheButtonPref));
  ASSERT_TRUE(prefs->GetBoolean(kAhoiShowToolkitButtonPref));
  prefs->SetBoolean(kAhoiToolkitEnabledPref, false);
  EXPECT_FALSE(cookie_button->GetVisible());
  EXPECT_FALSE(cache_button->GetVisible());
  EXPECT_FALSE(toolkit_button->GetVisible());

  // This mutates the same live profile and LocationBarView. The registered
  // master-pref callback must reveal the preselected compact action without a
  // browser restart or a second visibility-pref write.
  prefs->SetBoolean(kAhoiToolkitEnabledPref, true);
  EXPECT_FALSE(cookie_button->GetVisible());
  EXPECT_FALSE(cache_button->GetVisible());
  EXPECT_TRUE(toolkit_button->GetVisible());
}
