// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_extension_inventory.h"

#include <string>
#include <utility>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "base/base64.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "components/crx_file/id_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::importer::arc {
namespace {

// This key exercises metadata identity, not a trusted/installable CRX fixture.
constexpr char kTestKey[] = "arc-extension-inventory-test-public-key";

class ArcExtensionInventoryTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(temp_.CreateUniqueTempDir());
    source_.arc_root = base::MakeAbsoluteFilePath(temp_.GetPath()).AppendASCII("Arc");
    AddProfile("Default");
    AddProfile("Profile 1");
  }

  std::string Id() const { return crx_file::id_util::GenerateId(kTestKey); }

  base::FilePath ProfilePath(const std::string& name) const {
    return source_.arc_root.AppendASCII("User Data").AppendASCII(name);
  }

  base::FilePath ManifestPath(const std::string& profile,
                              const std::string& id) const {
    return ProfilePath(profile).AppendASCII("Extensions").AppendASCII(id)
        .AppendASCII("1.0_0").AppendASCII("manifest.json");
  }

  void WriteJson(const base::FilePath& path, const base::DictValue& dictionary) {
    ASSERT_TRUE(base::CreateDirectory(path.DirName()));
    std::string json;
    ASSERT_TRUE(base::JSONWriter::Write(dictionary, &json));
    ASSERT_TRUE(base::WriteFile(path, json));
  }

  void AddProfile(const std::string& name) {
    source_.browser_profiles.push_back({name, ProfilePath(name)});
    WriteJson(ProfilePath(name).AppendASCII("Preferences"), base::DictValue());
  }

  base::DictValue Manifest(int version = 3) const {
    return base::DictValue()
        .Set("name", "Inventory test")
        .Set("version", "1.0")
        .Set("manifest_version", version)
        .Set("key", base::Base64Encode(kTestKey))
        .Set("update_url", "https://clients2.google.com/service/update2/crx");
  }

  void InstallRecord(const std::string& profile,
                     const std::string& id,
                     const base::DictValue& manifest,
                     int location = 1,
                     bool from_store = true) {
    WriteJson(ManifestPath(profile, id), manifest);
    WriteJson(ProfilePath(profile).AppendASCII("Secure Preferences"),
              base::DictValue().Set("extensions", base::DictValue().Set(
                  "settings", base::DictValue().Set(id, base::DictValue()
                      .Set("location", location)
                      .Set("from_webstore", from_store)
                      .Set("path", id + "/1.0_0")
                      .Set("manifest", manifest.Clone())))));
  }

  ArcExtensionInventory Read(std::vector<std::string> profiles = {"Default"}) {
    return ReadArcExtensionInventory(source_, profiles);
  }

  base::ScopedTempDir temp_;
  ArcSource source_;
};

TEST_F(ArcExtensionInventoryTest, OnlyRegisteredPackagesAppear) {
  WriteJson(ManifestPath("Default", Id()), Manifest());
  auto empty = Read();
  EXPECT_EQ(empty.status, ArcExtensionInventoryStatus::kOk);
  EXPECT_TRUE(empty.entries.empty());
  InstallRecord("Default", Id(), Manifest());
  auto registered = Read();
  ASSERT_EQ(registered.status, ArcExtensionInventoryStatus::kOk);
  ASSERT_EQ(registered.entries.size(), 1u);
  EXPECT_EQ(registered.entries[0].id, Id());
  EXPECT_EQ(registered.entries[0].route, ArcExtensionRoute::kWebStore);
}

TEST_F(ArcExtensionInventoryTest, DeduplicatesAcrossSelectedProfiles) {
  InstallRecord("Default", Id(), Manifest());
  InstallRecord("Profile 1", Id(), Manifest());
  auto result = Read({"Default", "Profile 1"});
  ASSERT_EQ(result.status, ArcExtensionInventoryStatus::kOk);
  ASSERT_EQ(result.entries.size(), 1u);
  EXPECT_EQ(result.entries[0].profiles,
            (std::vector<std::string>{"Default", "Profile 1"}));
  EXPECT_EQ(Read({"Default", "Default"}).status,
            ArcExtensionInventoryStatus::kInvalidMetadata);
}

TEST_F(ArcExtensionInventoryTest, RespectsProfileSelection) {
  InstallRecord("Default", Id(), Manifest());
  auto other = Read({"Profile 1"});
  EXPECT_EQ(other.status, ArcExtensionInventoryStatus::kOk);
  EXPECT_TRUE(other.entries.empty());
  EXPECT_EQ(Read({"Profile 999"}).status,
            ArcExtensionInventoryStatus::kInvalidMetadata);
  EXPECT_EQ(Read({"../Default"}).status,
            ArcExtensionInventoryStatus::kInvalidMetadata);
}

TEST_F(ArcExtensionInventoryTest, ExcludesComponentsAndUnpackedPackages) {
  InstallRecord("Default", Id(), Manifest(), 5, false);
  EXPECT_TRUE(Read().entries.empty());
  InstallRecord("Default", Id(), Manifest(), 4, false);
  EXPECT_TRUE(Read().entries.empty());
}

TEST_F(ArcExtensionInventoryTest, RejectsGeneralManifestV2AndUntrustedSource) {
  InstallRecord("Default", Id(), Manifest(2));
  auto legacy = Read();
  ASSERT_EQ(legacy.entries.size(), 1u);
  EXPECT_EQ(legacy.entries[0].route, ArcExtensionRoute::kUnsupported);
  EXPECT_EQ(legacy.entries[0].unavailable_reason, "manifestV2");
  InstallRecord("Default", Id(), Manifest(), 1, false);
  auto untrusted = Read();
  ASSERT_EQ(untrusted.entries.size(), 1u);
  EXPECT_EQ(untrusted.entries[0].route, ArcExtensionRoute::kUnsupported);
  EXPECT_EQ(untrusted.entries[0].unavailable_reason, "source");
}

TEST_F(ArcExtensionInventoryTest, RejectsKeyAndManifestVersionSpoofing) {
  InstallRecord("Default", std::string(32, 'a'), Manifest());
  auto wrong_key = Read();
  ASSERT_EQ(wrong_key.entries.size(), 1u);
  EXPECT_EQ(wrong_key.entries[0].unavailable_reason, "identity");
  InstallRecord("Default", Id(), Manifest());
  auto changed = Manifest();
  changed.Set("version", "2.0");
  WriteJson(ManifestPath("Default", Id()), changed);
  auto wrong_version = Read();
  ASSERT_EQ(wrong_version.entries.size(), 1u);
  EXPECT_EQ(wrong_version.entries[0].route, ArcExtensionRoute::kUnsupported);
}

TEST_F(ArcExtensionInventoryTest, NeverAliasesLiteAndEitherClassicIdentity) {
  using namespace ahoi::extensions;
  InstallRecord("Default", kUboFormerClassicWebStoreExtensionId, Manifest(2));
  auto historical = Read();
  ASSERT_EQ(historical.entries.size(), 1u);
  EXPECT_EQ(historical.entries[0].id, kUboFormerClassicWebStoreExtensionId);
  EXPECT_EQ(historical.entries[0].unavailable_reason, "formerClassic");
  EXPECT_EQ(historical.entries[0].route, ArcExtensionRoute::kUnsupported);
  InstallRecord("Default", kUboClassicExtensionId, Manifest(2));
  auto forged_classic = Read();
  ASSERT_EQ(forged_classic.entries.size(), 1u);
  EXPECT_EQ(forged_classic.entries[0].id, kUboClassicExtensionId);
  EXPECT_EQ(forged_classic.entries[0].route, ArcExtensionRoute::kUnsupported);
  InstallRecord("Default", kUboLiteExtensionId, Manifest());
  auto forged_lite = Read();
  ASSERT_EQ(forged_lite.entries.size(), 1u);
  EXPECT_EQ(forged_lite.entries[0].id, kUboLiteExtensionId);
  EXPECT_EQ(forged_lite.entries[0].name, "uBlock Origin (Classic statt Lite)");
  // A takeover never installs Lite: the entry maps onto the Classic wish and
  // opens the verified Classic dialog. The identity itself is not rewritten.
  EXPECT_EQ(forged_lite.entries[0].route, ArcExtensionRoute::kPinnedClassic);
}

TEST_F(ArcExtensionInventoryTest, RejectsMetadataAndParentSymlinks) {
  InstallRecord("Default", Id(), Manifest());
  const auto prefs = ProfilePath("Default").AppendASCII("Secure Preferences");
  const auto outside = temp_.GetPath().AppendASCII("outside.json");
  ASSERT_TRUE(base::CopyFile(prefs, outside));
  ASSERT_TRUE(base::DeleteFile(prefs));
  ASSERT_TRUE(base::CreateSymbolicLink(outside, prefs));
  EXPECT_EQ(Read().status, ArcExtensionInventoryStatus::kInvalidMetadata);
  ASSERT_TRUE(base::DeleteFile(prefs));
  InstallRecord("Default", Id(), Manifest());
  const auto extensions = ProfilePath("Default").AppendASCII("Extensions");
  const auto moved = ProfilePath("Default").AppendASCII("moved");
  ASSERT_TRUE(base::Move(extensions, moved));
  ASSERT_TRUE(base::CreateSymbolicLink(moved, extensions));
  EXPECT_EQ(Read().status, ArcExtensionInventoryStatus::kInvalidMetadata);
}

TEST_F(ArcExtensionInventoryTest, FailsClosedOnInvalidOrOversizedPreferences) {
  const auto prefs = ProfilePath("Default").AppendASCII("Preferences");
  ASSERT_TRUE(base::WriteFile(prefs, "{invalid"));
  EXPECT_EQ(Read().status, ArcExtensionInventoryStatus::kInvalidMetadata);
  ASSERT_TRUE(base::WriteFile(prefs, std::string(2 * 1024 * 1024 + 1, ' ')));
  EXPECT_EQ(Read().status, ArcExtensionInventoryStatus::kInvalidMetadata);
}

TEST_F(ArcExtensionInventoryTest, ReadIsStableAndDoesNotCopyProfileData) {
  InstallRecord("Default", Id(), Manifest());
  const auto prefs = ProfilePath("Default").AppendASCII("Secure Preferences");
  const auto secrets = ProfilePath("Default").AppendASCII("Local Extension Settings");
  ASSERT_TRUE(base::CreateDirectory(secrets));
  ASSERT_TRUE(base::WriteFile(secrets.AppendASCII("sentinel"), "fixture-private-state"));
  std::string before;
  ASSERT_TRUE(base::ReadFileToString(prefs, &before));
  auto first = Read();
  auto second = Read();
  ASSERT_EQ(first.status, ArcExtensionInventoryStatus::kOk);
  EXPECT_EQ(first.fingerprint, second.fingerprint);
  std::string after;
  ASSERT_TRUE(base::ReadFileToString(prefs, &after));
  EXPECT_EQ(before, after);
  ASSERT_TRUE(base::ReadFileToString(secrets.AppendASCII("sentinel"), &after));
  EXPECT_EQ(after, "fixture-private-state");
  auto changed = Manifest();
  changed.Set("description", "metadata changed");
  WriteJson(ManifestPath("Default", Id()), changed);
  EXPECT_NE(first.fingerprint, Read().fingerprint);
}

}  // namespace
}  // namespace ahoi::importer::arc
