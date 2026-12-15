// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issues #122 and #124, the part the synthetic tests of
// command_tap_browsertest_mac.mm cannot cover (review 21 Nov, T1-T4): the
// keys and the pointer are real. ui_test_utils sends them through
// ui_controls to the key window, so Command-L, Option-Command-T and
// Shift-Option-Command-L take AppKit's own path (key equivalents, main menu,
// accelerator table), and the pointer really moves onto the seam. They need
// the interactive runner (ahoi_navigation_interactive_uitests: the
// application in front, nothing else driving keyboard or mouse).
//
// What each key does in Ahoi (not what Chromium's stock build does):
//  - Command-L opens the command bar (0085, kCommandBar), the main menu's
//    "Open Location" item carries the binding.
//  - Option-Command-T edits the address: the bar slides in, the field has
//    focus (kFocusAddressBar).
//  - Shift-Option-Command-L toggles the floating row in browser full
//    screen. Shift-Command-F remains sidebar search.

#import <AppKit/AppKit.h>

#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/shell/navigation_bar_test_fixture_mac.h"
#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

class AhoiCommandTapInteractiveUiTest : public AhoiNavigationBarTestBase {
 protected:
  void PressKey(ui::KeyboardCode key, bool shift, bool alt, bool command) {
    ASSERT_TRUE(ui_test_utils::SendKeyPressSync(browser(), key,
                                                /*control=*/false, shift, alt,
                                                command));
  }

  // A real pointer move reaches AppKit twice: NSApp's event loop, where local
  // event monitors (the row's MouseWatcher, the top-edge monitor) see it,
  // and the owner of the NSTrackingArea under the pointer, the
  // BridgedContentView that forwards it to Views. ui_controls without a
  // window only does the first, so Views never saw the move and the seam
  // never got OnMouseEntered (#124, run of 15 Dec: Views hit-tested the
  // pill, yet `engaged` stayed false); with the window it does the second.
  void MovePointerTo(const gfx::Point& screen_point) {
    ASSERT_TRUE(ui_test_utils::SendMouseMoveSync(screen_point));
    ASSERT_TRUE(ui_test_utils::SendMouseMoveSync(
        screen_point, browser_view()->GetWidget()->GetNativeWindow()));
  }

  ahoi::NavigationDomainPillView* pill() {
    for (views::View* child : browser_view()->children()) {
      if (auto* found =
              views::AsViewClass<ahoi::NavigationDomainPillView>(child)) {
        return found;
      }
    }
    return nullptr;
  }
};

// #122, T1/T2: the key itself, not IDC_FOCUS_LOCATION. Command-L with the
// bar hidden opens the command bar.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapInteractiveUiTest,
                       CommandLKeyOpensTheCommandBarFromAHiddenBar) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());
  ASSERT_FALSE(browser_view()->ahoi_modal_overlay_controller()
                   ->IsShowingAnyPanel());

  PressKey(ui::VKEY_L, /*shift=*/false, /*alt=*/false, /*command=*/true);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return browser_view()->ahoi_modal_overlay_controller()
        ->IsShowingAnyPanel();
  }));

  PressKey(ui::VKEY_ESCAPE, false, false, false);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return !browser_view()->ahoi_modal_overlay_controller()
                ->IsShowingAnyPanel();
  }));
}

// #122, T2: "Adresse bearbeiten" through the real key: the bar comes and the
// field has focus.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapInteractiveUiTest,
                       OptionCommandTKeyShowsTheBarWithTheFieldFocused) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());

  PressKey(ui::VKEY_T, /*shift=*/false, /*alt=*/true, /*command=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return AddressFieldFocused(); }));
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
}

// #122, T4: exercise Ahoi's visible row, not just the Chromium preference.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapInteractiveUiTest,
                       ToggleAddressBarInFullscreenWithShortcut) {
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_TRUE(browser_view()->IsFullscreen());
  ASSERT_NO_FATAL_FAILURE(HideTheBar());
  PrefService* const prefs = browser()->GetProfile()->GetPrefs();
  const bool before = prefs->GetBoolean(prefs::kShowFullscreenToolbar);

  PressKey(ui::VKEY_L, /*shift=*/true, /*alt=*/true, /*command=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  EXPECT_EQ(before, prefs->GetBoolean(prefs::kShowFullscreenToolbar));

  PressKey(ui::VKEY_L, /*shift=*/true, /*alt=*/true, /*command=*/true);
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
  EXPECT_EQ(before, prefs->GetBoolean(prefs::kShowFullscreenToolbar));

  prefs->SetBoolean(ahoi::appearance::kFloatingNavigationRevealNotchEnabledPref,
                    false);
  PressKey(ui::VKEY_L, /*shift=*/true, /*alt=*/true, /*command=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  EXPECT_FALSE(browser_view()->IsFullscreen());
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
}

// #124, T3 (replaces the HoveringTheSeam test removed in dcc5ed18): the
// pointer really moves onto the seam, the bar comes in one morph that never
// runs backwards, and away from the seam it goes.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapInteractiveUiTest,
                       HoveringTheSeamShowsTheBarAndLeavingHidesIt) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());
  ahoi::NavigationDomainPillView* const seam = pill();
  ASSERT_TRUE(seam);

  gfx::Point on_seam = gfx::ToRoundedPoint(seam->SeamBounds().CenterPoint());
  views::View::ConvertPointToScreen(seam, &on_seam);
  ASSERT_NO_FATAL_FAILURE(MovePointerTo(on_seam));

  double last_morph = 0.0;
  bool morph_ran_backwards = false;
  ASSERT_TRUE(base::test::RunUntil([&]() {
    const double morph = seam->morph();
    morph_ran_backwards |= morph < last_morph - 1e-6;
    last_morph = morph;
    return BarShown();
  }));
  EXPECT_FALSE(morph_ran_backwards);

  const gfx::Rect window_bounds = browser_view()->GetBoundsInScreen();
  ASSERT_NO_FATAL_FAILURE(MovePointerTo(gfx::Point(
      window_bounds.CenterPoint().x(), window_bounds.bottom() - 40)));
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
}
