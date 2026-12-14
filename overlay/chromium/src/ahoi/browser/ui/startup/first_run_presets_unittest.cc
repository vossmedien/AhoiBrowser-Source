// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/startup/first_run_presets.h"

#include "ahoi/browser/navigation/navigation_input_prefs.h"
#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/values.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::startup {
namespace {

class FirstRunPresetsTest : public testing::Test {
 protected:
  FirstRunPresetsTest() {
    appearance::RegisterProfilePrefs(prefs_.registry());
    session::RegisterProfilePrefs(prefs_.registry());
    // Registers the Peek preferences.
    navigation_input_prefs::RegisterProfilePrefs(prefs_.registry());
  }

  bool BookmarksVisible() const {
    return prefs_.GetBoolean(appearance::kSidebarBookmarkShelfVisiblePref);
  }
  bool AutoPeek() const {
    return prefs_.GetBoolean(popup::kAutoPeekFromSavedPagesPref);
  }
  bool ShiftClickPeek() const {
    return prefs_.GetBoolean(popup::kPeekOnShiftClickPref);
  }

  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(FirstRunPresetsTest, ArcPresetHidesBookmarksAndContinuesTheSession) {
  ApplyFirstRunPreset(&prefs_, GetFirstRunPreset(FirstRunSource::kArc));

  EXPECT_FALSE(BookmarksVisible());
  EXPECT_EQ(session::StartupMode::kContinue, session::GetStartupMode(prefs_));
  EXPECT_TRUE(AutoPeek());
  EXPECT_TRUE(ShiftClickPeek());
}

TEST_F(FirstRunPresetsTest, ChromePresetKeepsBookmarksAndPlainLinks) {
  ApplyFirstRunPreset(&prefs_, GetFirstRunPreset(FirstRunSource::kChrome));

  EXPECT_TRUE(BookmarksVisible());
  EXPECT_FALSE(AutoPeek());
  EXPECT_FALSE(ShiftClickPeek());
  // The start question stays the untouched product default.
  EXPECT_EQ(session::StartupMode::kAsk, session::GetStartupMode(prefs_));
  EXPECT_FALSE(prefs_.HasPrefPath(session::kStartupModePref));
}

// An accepted preset is a user choice, also where it equals today's default.
TEST_F(FirstRunPresetsTest, AppliedValuesAreStoredExplicitly) {
  ApplyFirstRunPreset(&prefs_, GetFirstRunPreset(FirstRunSource::kArc));
  EXPECT_TRUE(prefs_.HasPrefPath(appearance::kSidebarBookmarkShelfVisiblePref));
  EXPECT_TRUE(prefs_.HasPrefPath(popup::kAutoPeekFromSavedPagesPref));
  EXPECT_TRUE(prefs_.HasPrefPath(popup::kPeekOnShiftClickPref));
  EXPECT_TRUE(prefs_.HasPrefPath(session::kStartupModePref));
}

// The "product default" column of FIRST_RUN_CONCEPT.md: what a skipped
// step 2 leaves in place, and what the classic preset relies on for the
// start question.
TEST_F(FirstRunPresetsTest, ProductDefaultsMatchTheConcept) {
  EXPECT_TRUE(BookmarksVisible());
  EXPECT_TRUE(AutoPeek());
  EXPECT_TRUE(ShiftClickPeek());
  EXPECT_EQ(session::StartupMode::kAsk, session::GetStartupMode(prefs_));
  EXPECT_FALSE(
      prefs_.HasPrefPath(appearance::kSidebarBookmarkShelfVisiblePref));
  EXPECT_FALSE(prefs_.HasPrefPath(popup::kAutoPeekFromSavedPagesPref));
  EXPECT_FALSE(prefs_.HasPrefPath(popup::kPeekOnShiftClickPref));
}

TEST_F(FirstRunPresetsTest, ManagedPreferencesKeepTheirValue) {
  prefs_.SetManagedPref(appearance::kSidebarBookmarkShelfVisiblePref,
                        base::Value(true));
  prefs_.SetManagedPref(popup::kPeekOnShiftClickPref, base::Value(false));
  prefs_.SetManagedPref(session::kStartupModePref, base::Value("empty"));

  ApplyFirstRunPreset(&prefs_, GetFirstRunPreset(FirstRunSource::kArc));

  EXPECT_TRUE(BookmarksVisible());
  EXPECT_FALSE(ShiftClickPeek());
  EXPECT_EQ(session::StartupMode::kEmpty, session::GetStartupMode(prefs_));
  // The unmanaged preference of the same preset is still applied.
  EXPECT_TRUE(prefs_.HasPrefPath(popup::kAutoPeekFromSavedPagesPref));
  EXPECT_TRUE(AutoPeek());
}

// A policy on Chromium's bookmark bar decides the section; a stored value
// would only surface once the policy is lifted.
TEST_F(FirstRunPresetsTest, ManagedBookmarkBarKeepsTheBookmarksSection) {
  prefs_.registry()->RegisterBooleanPref(bookmarks::prefs::kShowBookmarkBar,
                                         false);
  prefs_.SetManagedPref(bookmarks::prefs::kShowBookmarkBar, base::Value(true));

  ApplyFirstRunPreset(&prefs_, GetFirstRunPreset(FirstRunSource::kArc));

  EXPECT_FALSE(
      prefs_.HasPrefPath(appearance::kSidebarBookmarkShelfVisiblePref));
  EXPECT_TRUE(appearance::IsSidebarBookmarkShelfVisible(prefs_));
  EXPECT_EQ(session::StartupMode::kContinue, session::GetStartupMode(prefs_));
}

TEST_F(FirstRunPresetsTest, MissingPrefServiceIsIgnored) {
  ApplyFirstRunPreset(nullptr, GetFirstRunPreset(FirstRunSource::kArc));
}

}  // namespace
}  // namespace ahoi::startup
