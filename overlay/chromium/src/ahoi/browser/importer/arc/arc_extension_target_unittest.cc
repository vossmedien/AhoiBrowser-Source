// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>
#include <vector>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/importer/arc/arc_extension_inventory.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::importer::arc {
namespace {

ArcExtensionEntry LiteEntry() {
  ArcExtensionEntry entry;
  entry.id = ahoi::extensions::kUboLiteExtensionId;
  entry.name = "uBlock Origin (Classic statt Lite)";
  entry.route = ArcExtensionRoute::kPinnedClassic;
  return entry;
}

// The user's real case: Arc brought Lite, Ahoi's profile has Lite but not
// Classic. The takeover must offer the verified Classic dialog and must never
// report the Lite package as the already satisfied Classic installation.
TEST(ArcExtensionTargetTest, LiteWithoutClassicOpensTheClassicDialog) {
  const std::vector<std::string> installed = {
      ahoi::extensions::kUboLiteExtensionId};
  EXPECT_EQ(DecideArcExtensionTargetAction(LiteEntry(), installed),
            ArcExtensionTargetAction::kShowClassicDialog);
  EXPECT_FALSE(ArcExtensionIsAlreadyInstalled(LiteEntry(), installed));
}

TEST(ArcExtensionTargetTest, LiteWithClassicIsAlreadyInstalled) {
  const std::vector<std::string> installed = {
      ahoi::extensions::kUboClassicExtensionId};
  EXPECT_EQ(DecideArcExtensionTargetAction(LiteEntry(), installed),
            ArcExtensionTargetAction::kAlreadyInstalled);
  EXPECT_TRUE(ArcExtensionIsAlreadyInstalled(LiteEntry(), installed));
}

TEST(ArcExtensionTargetTest, ClassicWithoutClassicOpensTheClassicDialog) {
  ArcExtensionEntry classic;
  classic.id = ahoi::extensions::kUboClassicExtensionId;
  classic.route = ArcExtensionRoute::kPinnedClassic;
  EXPECT_EQ(DecideArcExtensionTargetAction(classic, {}),
            ArcExtensionTargetAction::kShowClassicDialog);
}

TEST(ArcExtensionTargetTest, AnOrdinaryStoreEntryKeepsItsStoreRoute) {
  ArcExtensionEntry store;
  store.id = "aeblfdkhhhdcdjpifhhbdiojplfjncoa";
  store.route = ArcExtensionRoute::kWebStore;
  EXPECT_EQ(DecideArcExtensionTargetAction(store, {}),
            ArcExtensionTargetAction::kStoreInstall);
  EXPECT_EQ(DecideArcExtensionTargetAction(store, {store.id}),
            ArcExtensionTargetAction::kAlreadyInstalled);
}

TEST(ArcExtensionTargetTest, AnUnsupportedEntryCarriesNoTargetAction) {
  ArcExtensionEntry unsupported;
  unsupported.id = "aeblfdkhhhdcdjpifhhbdiojplfjncoa";
  unsupported.route = ArcExtensionRoute::kUnsupported;
  EXPECT_EQ(DecideArcExtensionTargetAction(unsupported, {}),
            ArcExtensionTargetAction::kUnsupported);
}

}  // namespace
}  // namespace ahoi::importer::arc
