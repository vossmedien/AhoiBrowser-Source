// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #122: a lone tap of Command shows the hidden address bar, and the next
// tap hides it again. The Command key's flags-changed events go through the
// application's own event queue into the browser window, so the window's
// event monitor, the tap detector and the navigation surface run as they do
// for a real key.
//
// Cause of the regression (23 Nov): key status moving within the browser
// window in the middle of the chord, to one of its own child windows or back,
// reset the press (held=0 without any flags event, the trace of 23 Nov) and
// the release then landed in the child window, which the monitor ignored. The
// tap was lost and the bar stayed hidden.

#import <AppKit/AppKit.h>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace {

constexpr unsigned short kCommandKeyCode = 55;  // kVK_Command
constexpr unsigned short kTKeyCode = 17;        // kVK_ANSI_T

void PostCommandFlags(NSWindow* window, bool down) {
  NSEvent* event =
      [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                             location:NSZeroPoint
                        modifierFlags:down ? NSEventModifierFlagCommand : 0
                            timestamp:NSProcessInfo.processInfo.systemUptime
                         windowNumber:window.windowNumber
                              context:nil
                           characters:@""
          charactersIgnoringModifiers:@""
                            isARepeat:NO
                              keyCode:kCommandKeyCode];
  [NSApp postEvent:event atStart:NO];
}

// A key press with modifiers, sent through NSApp as AppKit sends a real
// one: key equivalents, the main menu and the accelerator table all run.
void SendShortcut(NSWindow* window,
                  NSEventModifierFlags flags,
                  NSString* characters,
                  NSString* unmodified,
                  unsigned short key_code) {
  for (const NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
    NSEvent* event =
        [NSEvent keyEventWithType:type
                               location:NSZeroPoint
                          modifierFlags:flags
                              timestamp:NSProcessInfo.processInfo.systemUptime
                           windowNumber:window.windowNumber
                                context:nil
                             characters:characters
            charactersIgnoringModifiers:unmodified
                              isARepeat:NO
                                keyCode:key_code];
    [NSApp sendEvent:event];
  }
}

void TapCommand(NSWindow* window) {
  PostCommandFlags(window, /*down=*/true);
  PostCommandFlags(window, /*down=*/false);
}

void Wait(base::TimeDelta delay) {
  base::RunLoop run_loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitClosure(), delay);
  run_loop.Run();
}

}  // namespace

class AhoiCommandTapBrowserTest : public InProcessBrowserTest {
 protected:
  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  bool BarShown() {
    views::View* const top = browser_view()->top_container();
    return top->GetVisible() && top->layer() && top->layer()->opacity() == 1.0f;
  }

  bool BarHidden() { return !browser_view()->top_container()->GetVisible(); }

  // The address bar auto-hides over a focused page, as for the user.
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

IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       CommandTapShowsAndHidesTheHiddenAddressBar) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());

  TapCommand(window());
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  // The tap keeps it open past the auto-hide delay.
  Wait(base::Milliseconds(
           ahoi::appearance::kMinimumFloatingNavigationAutoHideDelayMs) +
       base::Seconds(1));
  EXPECT_TRUE(BarShown());

  TapCommand(window());
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
}

IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       HeldCommandShowsTheBarOnlyWhileHeld) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());

  PostCommandFlags(window(), /*down=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  // Longer than a tap: the release hides the bar instead of pinning it.
  Wait(base::Seconds(1));
  PostCommandFlags(window(), /*down=*/false);
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
}

// The regression of #122: key status moves to one of the browser window's
// own child windows while Command is down, and the release arrives there.
// The tap still toggles the bar. Before the fix the key change reset the
// press and the release in the child window was ignored: the bar stayed
// hidden.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       CommandTapSurvivesAKeyChangeWithinTheWindow) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());
  views::Widget child;
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.parent = browser_view()->GetWidget()->GetNativeView();
  params.activatable = views::Widget::InitParams::Activatable::kYes;
  params.bounds = gfx::Rect(browser_view()->GetBoundsInScreen().origin(),
                            gfx::Size(120, 80));
  child.Init(std::move(params));
  child.ShowInactive();
  NSWindow* const child_window = child.GetNativeWindow().GetNativeNSWindow();
  ASSERT_EQ(window(), child_window.parentWindow);

  PostCommandFlags(window(), /*down=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return !BarHidden(); }));
  [child_window makeKeyWindow];
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return NSApp.keyWindow == child_window; }));
  PostCommandFlags(child_window, /*down=*/false);

  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  // A tap, not a hold: it stays past the auto-hide delay.
  Wait(base::Milliseconds(
           ahoi::appearance::kMinimumFloatingNavigationAutoHideDelayMs) +
       base::Seconds(1));
  EXPECT_TRUE(BarShown());
  child.CloseNow();
}

// Key status leaving for another application drops a press under way: the
// release happens there, so the bar must not stay pinned by a held key.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       LosingKeyStatusReleasesAHeldCommand) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());
  PostCommandFlags(window(), /*down=*/true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  // A window outside the browser takes key status, as after Cmd-Tab.
  NSWindow* other =
      [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 200, 200)
                                  styleMask:NSWindowStyleMaskTitled
                                    backing:NSBackingStoreBuffered
                                      defer:NO];
  other.releasedWhenClosed = NO;
  [other makeKeyAndOrderFront:nil];
  if (NSApp.keyWindow != other) {
    // An inactive test application cannot move key status; post the
    // transition the monitor observes instead.
    [window() resignKeyWindow];
    [[NSNotificationCenter defaultCenter]
        postNotificationName:NSWindowDidResignKeyNotification
                      object:window()];
  }
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));
  [other close];
}

// The address field's own shortcut (Adresse bearbeiten, Option-Command-T)
// through AppKit's key path: the bar slides in and the field has focus at
// once, so typing starts during the motion (#122, review T2). Command-L is
// the command bar by design (0085, kCommandBar), not this field.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       AddressShortcutRevealsTheBarWithTheFieldFocused) {
  ASSERT_NO_FATAL_FAILURE(HideTheBar());

  SendShortcut(window(), NSEventModifierFlagCommand | NSEventModifierFlagOption,
               @"\u2020", @"t", kTKeyCode);
  ASSERT_TRUE(base::test::RunUntil([&]() { return AddressFieldFocused(); }));
  EXPECT_TRUE(browser_view()->top_container()->GetVisible());
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
}

// Full screen as in the window (#113, review T4): the row hides by itself
// in full screen too, a Command tap shows it and the next one hides it.
IN_PROC_BROWSER_TEST_F(AhoiCommandTapBrowserTest,
                       CommandTapShowsAndHidesTheBarInFullscreen) {
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_TRUE(browser_view()->IsFullscreen());
  ASSERT_FALSE(browser_view()->overlay_widget());
  ASSERT_NO_FATAL_FAILURE(HideTheBar());

  TapCommand(window());
  ASSERT_TRUE(base::test::RunUntil([&]() { return BarShown(); }));
  TapCommand(window());
  EXPECT_TRUE(base::test::RunUntil([&]() { return BarHidden(); }));

  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  EXPECT_FALSE(browser_view()->IsFullscreen());
}
