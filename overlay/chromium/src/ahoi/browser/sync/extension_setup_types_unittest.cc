// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/extension_setup_types.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

ExtensionDesiredConfiguration Desired(std::string id,
                                      ExtensionInstallSource source) {
  return ExtensionDesiredConfiguration{.extension_id = std::move(id),
                                       .source = source,
                                       .installed = true,
                                       .enabled = true};
}

TEST(ExtensionSetupTypesTest, OrdinaryStoreExtensionStaysValid) {
  EXPECT_TRUE(IsValidExtensionDesiredConfiguration(
      Desired("aeblfdkhhhdcdjpifhhbdiojplfjncoa",
              ExtensionInstallSource::kChromeWebStore)));
}

// The product wants the pinned Classic release. A synced wish for Lite must
// never become a generic Web Store download of Lite.
TEST(ExtensionSetupTypesTest, UboLiteIsNeverAGenericStoreTarget) {
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(
      Desired(kUboLiteExtensionId, ExtensionInstallSource::kChromeWebStore)));
}

TEST(ExtensionSetupTypesTest, UboLiteIsNotThePinnedClassicIdentity) {
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(
      Desired(kUboLiteExtensionId,
              ExtensionInstallSource::kPinnedUblockClassic)));
}

TEST(ExtensionSetupTypesTest, ClassicIdentitiesNeverRouteThroughTheStore) {
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(Desired(
      kUboClassicExtensionId, ExtensionInstallSource::kChromeWebStore)));
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(Desired(
      kUboFormerClassicWebStoreExtensionId,
      ExtensionInstallSource::kChromeWebStore)));
}

TEST(ExtensionSetupTypesTest, PinnedClassicIdentityStaysValid) {
  EXPECT_TRUE(IsValidExtensionDesiredConfiguration(
      Desired(kUboClassicExtensionId,
              ExtensionInstallSource::kPinnedUblockClassic)));
}

TEST(ExtensionSetupTypesTest, EnabledWithoutInstalledIsRejected) {
  auto desired = Desired("aeblfdkhhhdcdjpifhhbdiojplfjncoa",
                         ExtensionInstallSource::kChromeWebStore);
  desired.installed = false;
  desired.enabled = true;
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(desired));
}

TEST(ExtensionSetupTypesTest, IdentityOutsideTheProductAlphabetIsRejected) {
  EXPECT_FALSE(IsValidExtensionDesiredConfiguration(
      Desired("zeblfdkhhhdcdjpifhhbdiojplfjncoa",
              ExtensionInstallSource::kChromeWebStore)));
}

// "Lite wird höchstens als Classic-Wunsch abgebildet": the mapping keeps the
// user's install/enable intent and switches the routing to the pinned release.
TEST(ExtensionSetupTypesTest, LiteDesireBecomesTheClassicWish) {
  const auto mapped = ClassicWishFromUboLiteDesire(
      Desired(kUboLiteExtensionId, ExtensionInstallSource::kChromeWebStore));
  ASSERT_TRUE(mapped.has_value());
  EXPECT_EQ(mapped->extension_id, kUboClassicExtensionId);
  EXPECT_EQ(mapped->source, ExtensionInstallSource::kPinnedUblockClassic);
  EXPECT_TRUE(mapped->installed);
  EXPECT_TRUE(mapped->enabled);
  EXPECT_TRUE(IsValidExtensionDesiredConfiguration(*mapped));
}

TEST(ExtensionSetupTypesTest, MappedClassicWishKeepsADisabledIntent) {
  auto desired =
      Desired(kUboLiteExtensionId, ExtensionInstallSource::kChromeWebStore);
  desired.enabled = false;
  const auto mapped = ClassicWishFromUboLiteDesire(desired);
  ASSERT_TRUE(mapped.has_value());
  EXPECT_TRUE(mapped->installed);
  EXPECT_FALSE(mapped->enabled);
}

TEST(ExtensionSetupTypesTest, OnlyLiteDesiresAreMapped) {
  EXPECT_FALSE(
      ClassicWishFromUboLiteDesire(Desired(kUboClassicExtensionId,
                                           ExtensionInstallSource::
                                               kPinnedUblockClassic))
          .has_value());
  EXPECT_FALSE(
      ClassicWishFromUboLiteDesire(Desired("aeblfdkhhhdcdjpifhhbdiojplfjncoa",
                                           ExtensionInstallSource::
                                               kChromeWebStore))
          .has_value());
}

TEST(ExtensionSetupTypesTest, AnInvalidLiteTupleIsNotMappedToClassic) {
  auto desired =
      Desired(kUboLiteExtensionId, ExtensionInstallSource::kChromeWebStore);
  desired.installed = false;
  desired.enabled = true;  // "enabled but not installed" is not a wish.
  EXPECT_FALSE(ClassicWishFromUboLiteDesire(desired).has_value());
}

}  // namespace
}  // namespace ahoi::sync
