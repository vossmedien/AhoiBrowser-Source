// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/navigation_input_prefs.h"
#include "ahoi/browser/popup/link_peek.h"
#include "base/values.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::popup {
namespace {

constexpr const char* kPeekPrefs[] = {kAutoPeekFromSavedPagesPref,
                                      kPeekOnShiftClickPref};

// User decision G-PEEK (9 November 2026): a new profile previews Shift-clicks
// and links leaving a saved page.
TEST(LinkPeekPrefsTest, NewProfileHasBothPeekModesOn) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  navigation_input_prefs::RegisterProfilePrefs(prefs.registry());
  for (const char* pref : kPeekPrefs) {
    EXPECT_TRUE(prefs.GetBoolean(pref)) << pref;
    EXPECT_FALSE(prefs.HasPrefPath(pref)) << pref;
  }
}

// A profile that turned Peek off under the old default keeps that choice:
// the stored user value wins over the new default.
TEST(LinkPeekPrefsTest, ExplicitChoiceSurvivesTheNewDefault) {
  for (const bool stored : {false, true}) {
    sync_preferences::TestingPrefServiceSyncable prefs;
    for (const char* pref : kPeekPrefs) {
      prefs.SetUserPref(pref, base::Value(stored));
    }
    navigation_input_prefs::RegisterProfilePrefs(prefs.registry());
    for (const char* pref : kPeekPrefs) {
      EXPECT_EQ(stored, prefs.GetBoolean(pref)) << pref;
      EXPECT_TRUE(prefs.HasPrefPath(pref)) << pref;
    }
  }
}

// A switch flip stores a user value even when it equals the default, which
// is why a choice made under the old default (off) is still stored and
// survives the new one.
TEST(LinkPeekPrefsTest, EverySwitchFlipIsStoredExplicitly) {
  for (const bool chosen : {false, true}) {
    sync_preferences::TestingPrefServiceSyncable prefs;
    navigation_input_prefs::RegisterProfilePrefs(prefs.registry());
    for (const char* pref : kPeekPrefs) {
      prefs.SetBoolean(pref, chosen);
      EXPECT_EQ(chosen, prefs.GetBoolean(pref)) << pref;
      EXPECT_TRUE(prefs.HasPrefPath(pref)) << pref;
    }
  }
}

}  // namespace
}  // namespace ahoi::popup
