// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/sync_product_settings.h"

#include <algorithm>
#include <string>
#include <string_view>

#include "ahoi/browser/sync/navigation_setting_values.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

constexpr char kSidebarDensitySettingId[] = "ahoi.appearance.sidebar_density";
constexpr char kSidebarPositionSettingId[] = "ahoi.appearance.sidebar_position";

}  // namespace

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

TEST_F(SyncProductSettingsTest, SidebarDensityUsesIntegerEnumAllowlistBoundary) {
  EXPECT_TRUE(IsPermittedProductSettingId(kSidebarDensitySettingId));
  EXPECT_FALSE(
      EncodePermittedProductSetting(prefs_, kSidebarDensitySettingId));
  EXPECT_EQ("null", EncodePermittedProductSetting(
                        prefs_, kSidebarDensitySettingId, true));

  prefs_.SetInteger(kSidebarDensitySettingId, 0);
  EXPECT_EQ("0", EncodePermittedProductSetting(
                     prefs_, kSidebarDensitySettingId));

  EXPECT_TRUE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "2"));
  EXPECT_EQ(2, prefs_.GetInteger(kSidebarDensitySettingId));
  EXPECT_TRUE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "1.0"));
  EXPECT_EQ(1, prefs_.GetInteger(kSidebarDensitySettingId));

  EXPECT_FALSE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "-1"));
  EXPECT_FALSE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "3"));
  EXPECT_FALSE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "\"compact\""));
  EXPECT_FALSE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "true"));

  EXPECT_TRUE(ApplyPermittedProductSetting(
      &prefs_, kSidebarDensitySettingId, "null"));
  EXPECT_EQ(nullptr, prefs_.GetUserPrefValue(kSidebarDensitySettingId));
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

  static bool IsRevision2Id(std::string_view id) {
    constexpr std::string_view kRev2[] = {
        kSidebarDensitySettingId,
        appearance::kSidebarBookmarkShelfVisiblePref,
        appearance::kSidebarFavoritesVisiblePref,
        appearance::kSidebarUnreadBadgeEnabledPref,
        kSidebarPositionSettingId,
    };
    return std::ranges::contains(kRev2, id);
  }

  base::ListValue Revision0SupportedIds() const {
    base::ListValue ids;
    for (std::string_view id : GetPermittedProductSettingIds()) {
      if (id != kLinkRoutingSettingId && id != kShortcutBindingsSettingId &&
          !IsRevision2Id(id) && IsSupportedProductSetting(prefs_, id)) {
        ids.Append(id);
      }
    }
    return ids;
  }

  base::ListValue Revision1SupportedIds() const {
    base::ListValue ids = Revision0SupportedIds();
    ids.Append(kLinkRoutingSettingId);
    ids.Append(kShortcutBindingsSettingId);
    return ids;
  }

  bool Extend() {
    return ExtendCompletePermittedSelection(
        &prefs_, kPermittedSettingIdsPref, kPermittedSettingCatalogRevisionPref);
  }

  bool Selected(std::string_view id) const {
    return prefs_.GetList(kPermittedSettingIdsPref).contains(id);
  }
};

TEST_F(PermittedSelectionGrowthTest, CompleteSelectionGainsRevision1And2Ids) {
  ASSERT_FALSE(Revision0SupportedIds().empty());
  prefs_.SetList(kPermittedSettingIdsPref, Revision0SupportedIds());
  EXPECT_TRUE(Extend());
  EXPECT_TRUE(Selected(kLinkRoutingSettingId));
  EXPECT_TRUE(Selected(kShortcutBindingsSettingId));
  EXPECT_TRUE(Selected(kSidebarDensitySettingId));
  EXPECT_TRUE(Selected(appearance::kSidebarBookmarkShelfVisiblePref));
  EXPECT_TRUE(Selected(appearance::kSidebarFavoritesVisiblePref));
  EXPECT_TRUE(Selected(appearance::kSidebarUnreadBadgeEnabledPref));
  EXPECT_TRUE(Selected(kSidebarPositionSettingId));
  EXPECT_EQ(2, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));

  // A later deliberate opt-out of one setting survives restarts.
  base::ListValue reduced = Revision1SupportedIds();
  prefs_.SetList(kPermittedSettingIdsPref, std::move(reduced));
  EXPECT_FALSE(Extend());
  EXPECT_FALSE(Selected(kSidebarDensitySettingId));
}

TEST_F(PermittedSelectionGrowthTest, Revision1CompleteSelectionGainsRevision2) {
  prefs_.SetInteger(kPermittedSettingCatalogRevisionPref, 1);
  prefs_.SetList(kPermittedSettingIdsPref, Revision1SupportedIds());
  EXPECT_TRUE(Extend());
  EXPECT_TRUE(Selected(kSidebarDensitySettingId));
  EXPECT_TRUE(Selected(kSidebarPositionSettingId));
  EXPECT_EQ(2, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));
}

TEST_F(PermittedSelectionGrowthTest, UntouchedDefaultSelectionStaysDynamic) {
  EXPECT_TRUE(
      IsBrowserSettingsSelectionDefault(prefs_, kPermittedSettingIdsPref));
  EXPECT_FALSE(Extend());
  EXPECT_TRUE(
      IsBrowserSettingsSelectionDefault(prefs_, kPermittedSettingIdsPref));
  EXPECT_EQ(2, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));
}

TEST_F(PermittedSelectionGrowthTest, PartialOrEmptySelectionStaysAsIs) {
  base::ListValue partial = Revision1SupportedIds();
  ASSERT_GE(partial.size(), 2u);
  partial.erase(partial.begin());
  prefs_.SetList(kPermittedSettingIdsPref, std::move(partial));
  EXPECT_FALSE(Extend());
  EXPECT_FALSE(Selected(kSidebarDensitySettingId));
  EXPECT_EQ(2, prefs_.GetInteger(kPermittedSettingCatalogRevisionPref));

  prefs_.SetInteger(kPermittedSettingCatalogRevisionPref, 0);
  prefs_.SetList(kPermittedSettingIdsPref, base::ListValue());
  EXPECT_FALSE(Extend());
  EXPECT_TRUE(prefs_.GetList(kPermittedSettingIdsPref).empty());
  EXPECT_FALSE(
      IsBrowserSettingsSelectionDefault(prefs_, kPermittedSettingIdsPref));
}

}  // namespace ahoi::sync
