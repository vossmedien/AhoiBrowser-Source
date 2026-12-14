// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media/auto_pip_policy.h"

#include "base/feature_list.h"
#include "media/base/media_switches.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::auto_pip {
namespace {

// #64 AK4: the global switch replaces the per-site question.
TEST(AutoPipPolicyTest, AskCountsAsAllowed) {
  EXPECT_EQ(SiteSetting::kAllow, EffectiveSiteSetting(SiteSetting::kAsk));
}

TEST(AutoPipPolicyTest, ExplicitChoicesStay) {
  EXPECT_EQ(SiteSetting::kAllow, EffectiveSiteSetting(SiteSetting::kAllow));
  // Switch off (global default "block") or a per-site block wins.
  EXPECT_EQ(SiteSetting::kBlock, EffectiveSiteSetting(SiteSetting::kBlock));
}

// #64 AK2: silent and muted tabs trigger nothing.
TEST(AutoPipPolicyTest, OnlyAudibleUnmutedTabsCount) {
  EXPECT_TRUE(CountsAsAudible(/*recently_audible=*/true, /*muted=*/false));
  EXPECT_FALSE(CountsAsAudible(/*recently_audible=*/false, /*muted=*/false));
  EXPECT_FALSE(CountsAsAudible(/*recently_audible=*/true, /*muted=*/true));
  EXPECT_FALSE(CountsAsAudible(/*recently_audible=*/false, /*muted=*/true));
}

// #64 AK3 and #82 AK4: closing the floating window keeps the sound playing.
TEST(AutoPipPolicyTest, ClosingNeverPauses) {
  EXPECT_FALSE(ShouldPauseWhenWindowCloses());
}

TEST(AutoPipPolicyTest, StartsUnsuppressed) {
  ReentryGuard guard;
  EXPECT_FALSE(guard.ShouldSuppressAutoEnter());
}

// #64 AK3: closed in the background, it does not reopen right away.
TEST(AutoPipPolicyTest, ClosedInBackgroundSuppressesUntilReturn) {
  ReentryGuard guard;
  guard.OnWindowClosed(/*was_automatic=*/true,
                       /*tab_active_and_visible=*/false);
  EXPECT_TRUE(guard.ShouldSuppressAutoEnter());

  // A second background trigger in the same period stays suppressed.
  EXPECT_TRUE(guard.ShouldSuppressAutoEnter());

  guard.OnTabActiveAndVisible();
  EXPECT_FALSE(guard.ShouldSuppressAutoEnter());
}

// #64 AK1: the return to the tab closes the window; that must not block the
// next tab switch.
TEST(AutoPipPolicyTest, CloseOnReturnDoesNotSuppress) {
  ReentryGuard guard;
  guard.OnWindowClosed(/*was_automatic=*/true,
                       /*tab_active_and_visible=*/true);
  EXPECT_FALSE(guard.ShouldSuppressAutoEnter());
}

// A manual picture-in-picture window (opened by the page or the user) is not
// automatic; closing it does not change the automatic behavior.
TEST(AutoPipPolicyTest, ManualWindowDoesNotSuppress) {
  ReentryGuard guard;
  guard.OnWindowClosed(/*was_automatic=*/false,
                       /*tab_active_and_visible=*/false);
  EXPECT_FALSE(guard.ShouldSuppressAutoEnter());
}

// #64 AK4, second part: on an app switch the floating window opens only when
// the browser window is really covered. Chromium decides that through its
// window occlusion helper, which patch 0160 turns on by default: on macOS the
// tab's WebContents turns OCCLUDED only when AppKit reports the window as not
// visible, while a window that merely loses focus stays VISIBLE and opens
// nothing. Without the feature an app switch would never open it, so the
// default must stay on. The visible check is the named E2E step
// "E2E-64-K4b" of the collective integration.
TEST(AutoPipPolicyTest, WindowOcclusionTriggerIsOnByDefault) {
  EXPECT_TRUE(base::FeatureList::IsEnabled(
      media::kAutoPictureInPictureOnWindowOccluded));
}

}  // namespace
}  // namespace ahoi::auto_pip
