// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/extension_setup_setting.h"

#include <string>
#include <string_view>

#include "ahoi/browser/sync/browser_settings_sync_types.h"
#include "ahoi/browser/sync/extension_setup_types.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

// Builds the exact typed record the sync store carries for an extension wish.
// No clock, revision or device binding is needed for the decode boundary.
PermittedSettingRecord WishRecord(std::string_view extension_id,
                                  std::string_view source,
                                  bool installed,
                                  bool enabled) {
  const std::string setting_id = ExtensionSetupSettingId(extension_id);
  PermittedSettingRecord record;
  record.id = BrowserSettingRecordId(setting_id);
  record.setting_id = setting_id;
  record.value_json = std::string("{\"source\":\"") + std::string(source) +
                      "\",\"installed\":" + (installed ? "true" : "false") +
                      ",\"enabled\":" + (enabled ? "true" : "false") + "}";
  return record;
}

// The restore boundary, not a helper in isolation: a synced record for Lite is
// decoded as the pinned Classic wish, which is what the native operation then
// receives. Removing the mapping from DecodeExtensionSetupSetting fails this.
TEST(ExtensionSetupWishTest, SyncedLiteWishDecodesAsTheClassicWish) {
  const auto decoded = DecodeExtensionSetupSetting(WishRecord(
      kUboLiteExtensionId, "chromeWebStore", /*installed=*/true,
      /*enabled=*/true));
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->extension_id, kUboClassicExtensionId);
  EXPECT_EQ(decoded->source, ExtensionInstallSource::kPinnedUblockClassic);
  EXPECT_TRUE(decoded->installed);
  EXPECT_TRUE(decoded->enabled);
  EXPECT_TRUE(IsValidExtensionDesiredConfiguration(*decoded));
}

TEST(ExtensionSetupWishTest, SyncedLiteDisableWishKeepsTheUserIntent) {
  const auto decoded = DecodeExtensionSetupSetting(WishRecord(
      kUboLiteExtensionId, "chromeWebStore", /*installed=*/true,
      /*enabled=*/false));
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->extension_id, kUboClassicExtensionId);
  EXPECT_TRUE(decoded->installed);
  EXPECT_FALSE(decoded->enabled);
}

// An ordinary Web Store wish is not rewritten and stays on its own route.
TEST(ExtensionSetupWishTest, OrdinaryStoreWishSurvivesDecoding) {
  const auto decoded = DecodeExtensionSetupSetting(WishRecord(
      "aeblfdkhhhdcdjpifhhbdiojplfjncoa", "chromeWebStore",
      /*installed=*/true, /*enabled=*/true));
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->extension_id, "aeblfdkhhhdcdjpifhhbdiojplfjncoa");
  EXPECT_EQ(decoded->source, ExtensionInstallSource::kChromeWebStore);
}

// Claiming the Lite identity under the pinned-Classic route is not a wish and
// must never be restored.
TEST(ExtensionSetupWishTest, ALiteRecordOutsideTheStoreRouteIsNotRestored) {
  EXPECT_FALSE(DecodeExtensionSetupSetting(WishRecord(
      kUboLiteExtensionId, "pinnedUblockClassic", /*installed=*/true,
      /*enabled=*/true)));
}

TEST(ExtensionSetupWishTest, AnInvalidWishIsNotRestored) {
  const auto resolved = ResolveExtensionRestoreWish(
      ExtensionDesiredConfiguration{.extension_id = "zeblfdkhhhdcdjpifhhbdiojplfjncoa",
                                    .source =
                                        ExtensionInstallSource::kChromeWebStore,
                                    .installed = true,
                                    .enabled = true});
  EXPECT_FALSE(resolved);
}

}  // namespace
}  // namespace ahoi::sync
