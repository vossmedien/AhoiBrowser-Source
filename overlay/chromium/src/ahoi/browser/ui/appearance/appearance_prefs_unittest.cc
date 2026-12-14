// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/appearance_prefs.h"

#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "base/values.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_MAC)
#include "base/mac/mac_util.h"
#endif
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::appearance {

class AppearancePrefsTest : public testing::Test {
 protected:
  void SetUp() override { RegisterProfilePrefs(prefs_.registry()); }

  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(AppearancePrefsTest, ProductDefaultsAreProfilePersistent) {
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(base::mac::MacOSMajorVersion() >= 26, IsGlassEnabled(prefs_));
#else
  EXPECT_FALSE(IsGlassEnabled(prefs_));
#endif
  EXPECT_TRUE(IsSidebarPageTintEnabled(prefs_));

  const FloatingNavigationPreferences navigation =
      GetFloatingNavigationPreferences(prefs_);
  EXPECT_TRUE(navigation.auto_hide_enabled);
  EXPECT_TRUE(navigation.reveal_notch_enabled);
  EXPECT_EQ(base::Milliseconds(kDefaultFloatingNavigationAutoHideDelayMs),
            navigation.auto_hide_delay);
}

TEST_F(AppearancePrefsTest, SidebarPageTintRoundTrips) {
  prefs_.SetBoolean(kSidebarPageTintEnabledPref, true);
  EXPECT_TRUE(IsSidebarPageTintEnabled(prefs_));

  prefs_.SetBoolean(kSidebarPageTintEnabledPref, false);
  EXPECT_FALSE(IsSidebarPageTintEnabled(prefs_));
}

TEST_F(AppearancePrefsTest, SidebarUnreadBadgeIsOffUntilSwitchedOn) {
  EXPECT_FALSE(IsSidebarUnreadBadgeEnabled(prefs_));
  EXPECT_TRUE(CanToggleSidebarUnreadBadge(prefs_));

  prefs_.SetBoolean(kSidebarUnreadBadgeEnabledPref, true);
  EXPECT_TRUE(IsSidebarUnreadBadgeEnabled(prefs_));

  prefs_.SetManagedPref(kSidebarUnreadBadgeEnabledPref, base::Value(false));
  EXPECT_FALSE(IsSidebarUnreadBadgeEnabled(prefs_));
  EXPECT_FALSE(CanToggleSidebarUnreadBadge(prefs_));
}

TEST_F(AppearancePrefsTest, SidebarPositionIsLeftUntilTheUserMovesIt) {
  EXPECT_EQ(SidebarPosition::kLeft, GetSidebarPosition(prefs_));
  EXPECT_TRUE(CanChangeSidebarPosition(prefs_));
  // Nothing is written for a profile that never chose a side.
  EXPECT_FALSE(prefs_.GetUserPrefValue(kSidebarPositionPref));
}

TEST_F(AppearancePrefsTest, TheChosenSidebarPositionIsStoredInTheProfile) {
  EXPECT_TRUE(SetSidebarPosition(prefs_, SidebarPosition::kRight));
  EXPECT_EQ(SidebarPosition::kRight, GetSidebarPosition(prefs_));
  // The user store is what a restart reads back.
  const base::Value* const stored =
      prefs_.GetUserPrefValue(kSidebarPositionPref);
  ASSERT_TRUE(stored);
  EXPECT_EQ(base::Value(1), *stored);

  EXPECT_TRUE(SetSidebarPosition(prefs_, SidebarPosition::kLeft));
  EXPECT_EQ(SidebarPosition::kLeft, GetSidebarPosition(prefs_));
}

TEST_F(AppearancePrefsTest, AnUnknownStoredSidebarPositionReadsAsLeft) {
  prefs_.SetInteger(kSidebarPositionPref, 7);
  EXPECT_EQ(SidebarPosition::kLeft, GetSidebarPosition(prefs_));
  prefs_.SetInteger(kSidebarPositionPref, -1);
  EXPECT_EQ(SidebarPosition::kLeft, GetSidebarPosition(prefs_));
}

TEST_F(AppearancePrefsTest, APolicySidebarPositionCannotBeChanged) {
  prefs_.SetManagedPref(kSidebarPositionPref, base::Value(1));
  EXPECT_EQ(SidebarPosition::kRight, GetSidebarPosition(prefs_));
  EXPECT_FALSE(CanChangeSidebarPosition(prefs_));
  EXPECT_FALSE(SetSidebarPosition(prefs_, SidebarPosition::kLeft));
  EXPECT_EQ(SidebarPosition::kRight, GetSidebarPosition(prefs_));
}

TEST_F(AppearancePrefsTest, NavigationConfigurationRoundTrips) {
  prefs_.SetBoolean(kFloatingNavigationAutoHideEnabledPref, false);
  prefs_.SetBoolean(kFloatingNavigationRevealNotchEnabledPref, false);
  prefs_.SetInteger(kFloatingNavigationAutoHideDelayMsPref, 2000);

  const FloatingNavigationPreferences navigation =
      GetFloatingNavigationPreferences(prefs_);
  EXPECT_FALSE(navigation.auto_hide_enabled);
  EXPECT_FALSE(navigation.reveal_notch_enabled);
  EXPECT_EQ(base::Seconds(2), navigation.auto_hide_delay);
}

TEST_F(AppearancePrefsTest, NavigationDelayIsClampedAtReadBoundary) {
  prefs_.SetInteger(kFloatingNavigationAutoHideDelayMsPref, -1);
  EXPECT_EQ(base::Milliseconds(kMinimumFloatingNavigationAutoHideDelayMs),
            GetFloatingNavigationPreferences(prefs_).auto_hide_delay);

  prefs_.SetInteger(kFloatingNavigationAutoHideDelayMsPref, 60000);
  EXPECT_EQ(base::Milliseconds(kMaximumFloatingNavigationAutoHideDelayMs),
            GetFloatingNavigationPreferences(prefs_).auto_hide_delay);
}

}  // namespace ahoi::appearance
