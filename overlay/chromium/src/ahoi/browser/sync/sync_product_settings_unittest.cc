// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/sync_product_settings.h"

#include <string>
#include <string_view>

#include "ahoi/browser/sync/navigation_setting_values.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "base/containers/contains.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {

class SyncProductSettingsTest : public testing::Test {
 protected:
  void SetUp() override { appearance::RegisterProfilePrefs(prefs_.registry()); }

  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(SyncProductSettingsTest, SidebarPageTintUsesBooleanAllowlistBoundary) {
  EXPECT_TRUE(
      IsPermittedProductSettingId(appearance::kSidebarPageTintEnabledPref));
  EXPECT_FALSE(EncodePermittedProductSetting(
      prefs_, appearance::kSidebarPageTintEnabledPref));
  EXPECT_EQ("null", EncodePermittedProductSetting(
                        prefs_, appearance::kSidebarPageTintEnabledPref, true));
  prefs_.SetBoolean(appearance::kSidebarPageTintEnabledPref, false);
  const std::optional<std::string> encoded = EncodePermittedProductSetting(
      prefs_, appearance::kSidebarPageTintEnabledPref);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_EQ("false", *encoded);

  EXPECT_TRUE(ApplyPermittedProductSetting(
      &prefs_, appearance::kSidebarPageTintEnabledPref, "true"));
  EXPECT_TRUE(appearance::IsSidebarPageTintEnabled(prefs_));
  EXPECT_FALSE(ApplyPermittedProductSetting(
      &prefs_, appearance::kSidebarPageTintEnabledPref, "1"));
  EXPECT_TRUE(ApplyPermittedProductSetting(
      &prefs_, appearance::kSidebarPageTintEnabledPref, "null"));
  EXPECT_EQ(nullptr,
            prefs_.GetUserPrefValue(appearance::kSidebarPageTintEnabledPref));
}

class PermittedSelectionGrowthTest : public SyncProductSettingsTest {
 protected:
  void SetUp() override {
    SyncProductSettingsTest::SetUp();
    RegisterProfilePrefs(prefs_.registry());
    // Registered by navigation/ in the product; sync may not include it.
    prefs_.registry()->RegisterDictionaryPref(kLinkRoutingSettingId);
    prefs_.registry()->RegisterDictionaryPref(kShortcutBindingsSettingId);
  }

  base::ListValue EarlierSupportedIds() const {
    base::ListValue ids;
    for (std::string_view id : GetPermittedProductSettingIds()) {
      if (id != kLinkRoutingSettingId && id != kShortcutBindingsSettingId &&
          IsSupportedProductSetting(prefs_, id)) {
        ids.Append(id);
      }
    }
    return ids;
  }

  bool Extend() {
    return ExtendCompletePermittedSelection(
        &prefs_, kPermittedSettingIdsPref, kPermittedSettingCatalogRevisionPref);
  }

  bool Selected(std::string_view id) const {
    return base::Contains(prefs_.GetList(kPermittedSettingIdsPref),
                          base::Value(id));
  }
};

TEST_F(PermittedSelectionGrowthTest, CompleteSelectionGainsNavigationIds) {
  ASSERT_FALSE(EarlierSupportedIds().empty());
  prefs_.SetList(kPermittedSettingIdsPref, EarlierSupportedIds());
  EXPECT_TRUE(Extend());
  EXPECT_TRUE(Selected(kLinkRoutingSettingId));
  EXPECT_TRUE(Selected(kShortcutBindingsSettingId));
  EXPECT_EQ(1, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));

  // A later deliberate opt-out of one navigation ID survives restarts.
  base::ListValue reduced = EarlierSupportedIds();
  reduced.Append(kShortcutBindingsSettingId);
  prefs_.SetList(kPermittedSettingIdsPref, std::move(reduced));
  EXPECT_FALSE(Extend());
  EXPECT_FALSE(Selected(kLinkRoutingSettingId));
}

TEST_F(PermittedSelectionGrowthTest, PartialOrEmptySelectionStaysAsIs) {
  base::ListValue partial = EarlierSupportedIds();
  ASSERT_GE(partial.size(), 2u);
  partial.erase(partial.begin());
  prefs_.SetList(kPermittedSettingIdsPref, std::move(partial));
  EXPECT_FALSE(Extend());
  EXPECT_FALSE(Selected(kLinkRoutingSettingId));
  EXPECT_EQ(1, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));

  prefs_.SetInteger(kPermittedSettingCatalogRevisionPref, 0);
  prefs_.SetList(kPermittedSettingIdsPref, base::ListValue());
  EXPECT_FALSE(Extend());
  EXPECT_TRUE(prefs_.GetList(kPermittedSettingIdsPref).empty());
}

}  // namespace ahoi::sync
