// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff_prefs.h"

#include "components/pref_registry/pref_registry_syncable.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::media_handoff {
namespace {

class MediaHandoffPrefsTest : public testing::Test {
 protected:
  MediaHandoffPrefsTest() { RegisterProfilePrefs(prefs_.registry()); }

  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(MediaHandoffPrefsTest, RulesAreDeviceLocalAndStartEmpty) {
  for (const char* pref : {kSafariSitesPref, kNoNoticeSitesPref}) {
    EXPECT_TRUE(Sites(prefs_, pref).empty()) << pref;
    // Not syncable: Chrome Sync never sees the list, and the Ahoi Sync catalogue
    // does not list it either.
    EXPECT_EQ(0u, prefs_.registry()->GetRegistrationFlags(pref) &
                      user_prefs::PrefRegistrySyncable::SYNCABLE_PREF)
        << pref;
  }
}

TEST_F(MediaHandoffPrefsTest, AddRemoveAndKeepListsApart) {
  EXPECT_TRUE(AddSite(prefs_, kSafariSitesPref, "netflix.com"));
  EXPECT_FALSE(AddSite(prefs_, kSafariSitesPref, "netflix.com"));
  EXPECT_FALSE(AddSite(prefs_, kSafariSitesPref, ""));
  EXPECT_TRUE(AddSite(prefs_, kNoNoticeSitesPref, "example.test"));

  EXPECT_TRUE(HasSite(prefs_, kSafariSitesPref, "netflix.com"));
  EXPECT_FALSE(HasSite(prefs_, kNoNoticeSitesPref, "netflix.com"));
  EXPECT_FALSE(HasSite(prefs_, kSafariSitesPref, ""));
  EXPECT_EQ(std::vector<std::string>{"netflix.com"},
            Sites(prefs_, kSafariSitesPref));

  EXPECT_FALSE(RemoveSite(prefs_, kSafariSitesPref, "example.test"));
  EXPECT_TRUE(RemoveSite(prefs_, kSafariSitesPref, "netflix.com"));
  EXPECT_TRUE(Sites(prefs_, kSafariSitesPref).empty());
  EXPECT_TRUE(HasSite(prefs_, kNoNoticeSitesPref, "example.test"));
}

}  // namespace
}  // namespace ahoi::media_handoff
