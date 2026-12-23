// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The pref contract of T3: one dictionary, D1 defaults for a fresh profile and
// DefaultSettings() as the fallback for every rejected document.

#include "ahoi/browser/ui/site_groups/site_group_prefs.h"

#include <utility>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "base/values.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::site_groups {

class SiteGroupPrefsTest : public testing::Test {
 protected:
  void SetUp() override { RegisterProfilePrefs(prefs_.registry()); }

  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(SiteGroupPrefsTest, FreshProfileReadsDecisionD1Defaults) {
  // The registered default is an empty dictionary (D1: base set, threshold
  // off), so the pref itself stays untouched until the user changes something.
  EXPECT_TRUE(prefs_.GetDict(kSiteGroupsSettingsPref).empty());
  EXPECT_EQ(DefaultSettings(), GetSiteGroupSettings(prefs_));
}

TEST_F(SiteGroupPrefsTest, StoredSettingsRoundTrip) {
  SiteGroupSettings settings = DefaultSettings();
  settings.threshold = 4;
  prefs_.SetDict(kSiteGroupsSettingsPref, SettingsToValue(settings));
  EXPECT_EQ(settings, GetSiteGroupSettings(prefs_));
}

TEST_F(SiteGroupPrefsTest, RejectedDocumentsFallBackToDefaults) {
  base::DictValue future;
  future.Set("version", 2);
  prefs_.SetDict(kSiteGroupsSettingsPref, std::move(future));
  EXPECT_EQ(DefaultSettings(), GetSiteGroupSettings(prefs_));

  base::DictValue out_of_range = SettingsToValue(DefaultSettings());
  out_of_range.Set("threshold", 1);
  prefs_.SetDict(kSiteGroupsSettingsPref, std::move(out_of_range));
  EXPECT_EQ(DefaultSettings(), GetSiteGroupSettings(prefs_));
}

TEST_F(SiteGroupPrefsTest, IsOffUntilTheUserTurnsItOn) {
  EXPECT_FALSE(AreSiteGroupsEnabled(prefs_));
  prefs_.SetBoolean(kSiteGroupsEnabledPref, true);
  EXPECT_TRUE(AreSiteGroupsEnabled(prefs_));
}

TEST_F(SiteGroupPrefsTest, RemembersClosedGroupsPerSpace) {
  SetSiteGroupCollapsed(prefs_, "space-a", "base-youtube", true);
  SetSiteGroupCollapsed(prefs_, "space-b", "auto:example.org", true);
  EXPECT_TRUE(IsSiteGroupCollapsed(prefs_, "space-a", "base-youtube"));
  EXPECT_FALSE(IsSiteGroupCollapsed(prefs_, "space-b", "base-youtube"));

  ForgetCollapsedSiteGroups(prefs_, {"space-b"});
  EXPECT_FALSE(IsSiteGroupCollapsed(prefs_, "space-a", "base-youtube"));
  EXPECT_TRUE(IsSiteGroupCollapsed(prefs_, "space-b", "auto:example.org"));

  SetSiteGroupCollapsed(prefs_, "space-b", "auto:example.org", false);
  EXPECT_TRUE(prefs_.GetList(kSiteGroupsCollapsedPref).empty());
}

TEST_F(SiteGroupPrefsTest, UnregisteredProfileReadsDefaults) {
  sync_preferences::TestingPrefServiceSyncable bare;
  EXPECT_EQ(DefaultSettings(), GetSiteGroupSettings(bare));
}

}  // namespace ahoi::site_groups
