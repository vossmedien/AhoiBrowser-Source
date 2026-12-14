// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/extension_actions.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/extensions/ubo_authorization.h"
#include "ahoi/browser/extensions/ubo_catalog.h"
#include "ahoi/browser/extensions/ubo_package_verifier.h"
#include "ahoi/browser/extensions/ubo_product_config.h"
#include "base/base64.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "base/version.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/test/browser_task_environment.h"
#include "crypto/hash.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

constexpr char kStoreExtensionId[] = "cccccccccccccccccccccccccccccccc";
constexpr char kUnpackedExtensionId[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
constexpr char kUnknownExtensionId[] = "dddddddddddddddddddddddddddddddd";

// Null-safe readers keep a missing field a test failure instead of a crash.
std::string StringField(const base::DictValue& dict, std::string_view key) {
  const std::string* value = dict.FindString(key);
  EXPECT_TRUE(value) << "missing string field: " << std::string(key);
  return value ? *value : std::string();
}

bool BoolField(const base::DictValue& dict, std::string_view key) {
  const std::optional<bool> value = dict.FindBool(key);
  EXPECT_TRUE(value.has_value())
      << "missing boolean field: " << std::string(key);
  return value.value_or(false);
}

const base::DictValue* FindExtension(const base::ListValue& list,
                                     std::string_view extension_id) {
  for (const base::Value& entry : list) {
    const base::DictValue* dict = entry.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString("id");
    if (id && *id == extension_id) {
      return dict;
    }
  }
  return nullptr;
}

ControlParams SourceParams(std::string_view source) {
  ControlParams params;
  params.Set("source", std::string(source));
  return params;
}

ControlParams EnabledParams(std::string_view extension_id, bool enabled) {
  ControlParams params;
  params.Set("extensionId", std::string(extension_id));
  params.Set("enabled", enabled);
  return params;
}

ControlParams UninstallParams(std::string_view extension_id, bool confirm) {
  ControlParams params;
  params.Set("extensionId", std::string(extension_id));
  params.Set("confirm", confirm);
  return params;
}

class ExtensionActionsTest : public ::testing::Test {
 public:
  void SetUp() override {
    profile_ = TestingProfile::Builder().Build();
    // browser_prefs.cc registers these for the real browser; the test profile
    // needs the same registry before committed uBO authorization can be read.
    ::ahoi::extensions::RegisterProfilePrefs(
        profile_->GetTestingPrefService()->registry());
  }

 protected:
  ::extensions::ExtensionRegistry* registry() {
    return ::extensions::ExtensionRegistry::Get(profile_.get());
  }

  scoped_refptr<const ::extensions::Extension> MakeExtension(
      std::string id,
      std::string name,
      std::string version,
      ::extensions::mojom::ManifestLocation location,
      bool from_webstore = false,
      int manifest_version = 3) {
    ::extensions::ExtensionBuilder builder(std::move(name));
    builder.SetID(std::move(id))
        .SetVersion(std::move(version))
        .SetLocation(location)
        .SetManifestVersion(manifest_version);
    if (from_webstore) {
      builder.AddFlags(::extensions::Extension::FROM_WEBSTORE);
    }
    return builder.Build();
  }

  // The fixed Classic identity without any committed authorization: a package
  // that merely reuses the ID.
  scoped_refptr<const ::extensions::Extension> MakePlainClassic() {
    return MakeExtension(::ahoi::extensions::kUboClassicExtensionId,
                         "uBlock Origin",
                         ::ahoi::extensions::kUboClassicVersion,
                         ::extensions::mojom::ManifestLocation::kInternal,
                         /*from_webstore=*/false, /*manifest_version=*/2);
  }

  // The pinned Classic identity together with the matching committed
  // authorization; only that pair counts as the verified package.
  scoped_refptr<const ::extensions::Extension> MakeAuthorizedClassic() {
    std::array<uint8_t, 32> key;
    key.fill(0x42);
    scoped_refptr<const ::extensions::Extension> extension =
        ::extensions::ExtensionBuilder("uBlock Origin")
            .SetManifestVersion(2)
            .SetVersion(::ahoi::extensions::kUboClassicVersion)
            .SetLocation(::extensions::mojom::ManifestLocation::kInternal)
            .SetID(::ahoi::extensions::kUboClassicExtensionId)
            .SetManifestKey("key", base::Base64Encode(key))
            .Build();

    ::ahoi::extensions::UboCatalogEntry entry;
    entry.sequence = 1;
    entry.extension_id = ::ahoi::extensions::kUboClassicExtensionId;
    entry.version = base::Version(::ahoi::extensions::kUboClassicVersion);
    entry.package_sha256 = std::string(64, 'a');
    entry.crx_public_key_sha256 =
        base::HexEncodeLower(crypto::hash::Sha256(key));
    entry.update_manifest_url =
        GURL("https://updates.ahoi.example/ubo-update.xml");

    ::ahoi::extensions::VerifiedUboPackage package;
    package.extension_id = entry.extension_id;
    package.package_sha256 = entry.package_sha256;
    package.crx_public_key_sha256 = entry.crx_public_key_sha256;

    auto authorization = ::ahoi::extensions::BeginUboInstallAuthorization(
        profile_->GetPrefs(), entry, package);
    if (!authorization.has_value()) {
      ADD_FAILURE() << "the install authorization was not created";
      return extension;
    }
    if (!(*authorization)->Commit(*extension).has_value()) {
      ADD_FAILURE() << "the install authorization was not committed";
    }
    return extension;
  }

  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<TestingProfile> profile_;
};

TEST_F(ExtensionActionsTest, ListIsEmptyForAProfileWithoutExtensions) {
  ControlResult result = List(profile_.get());
  ASSERT_TRUE(result.ok) << result.error_code;
  const base::ListValue* extensions = result.value.FindList("extensions");
  ASSERT_TRUE(extensions);
  EXPECT_TRUE(extensions->empty());
}

TEST_F(ExtensionActionsTest, ListReportsIdentityStateSourceAndLocation) {
  scoped_refptr<const ::extensions::Extension> store = MakeExtension(
      kStoreExtensionId, "Store Extension", "2.0.0",
      ::extensions::mojom::ManifestLocation::kInternal,
      /*from_webstore=*/true);
  scoped_refptr<const ::extensions::Extension> unpacked = MakeExtension(
      kUnpackedExtensionId, "Unpacked Extension", "0.1",
      ::extensions::mojom::ManifestLocation::kUnpacked);
  scoped_refptr<const ::extensions::Extension> classic =
      MakeAuthorizedClassic();
  ASSERT_TRUE(registry()->AddEnabled(store));
  ASSERT_TRUE(registry()->AddDisabled(unpacked));
  ASSERT_TRUE(registry()->AddEnabled(classic));
  ASSERT_TRUE(registry()->AddReady(classic));

  ControlResult result = List(profile_.get());
  ASSERT_TRUE(result.ok) << result.error_code;
  const base::ListValue* extensions = result.value.FindList("extensions");
  ASSERT_TRUE(extensions);
  ASSERT_EQ(3u, extensions->size());

  // Stable ID order, so an agent's diff between two calls is meaningful.
  std::vector<std::string> ids;
  for (const base::Value& entry : *extensions) {
    ASSERT_TRUE(entry.GetIfDict());
    ids.push_back(StringField(*entry.GetIfDict(), "id"));
  }
  EXPECT_EQ(std::vector<std::string>(
                {kUnpackedExtensionId, kStoreExtensionId,
                 ::ahoi::extensions::kUboClassicExtensionId}),
            ids);

  const base::DictValue* unpacked_entry =
      FindExtension(*extensions, kUnpackedExtensionId);
  ASSERT_TRUE(unpacked_entry);
  EXPECT_EQ("Unpacked Extension", StringField(*unpacked_entry, "name"));
  EXPECT_EQ("0.1", StringField(*unpacked_entry, "version"));
  EXPECT_FALSE(BoolField(*unpacked_entry, "enabled"));
  EXPECT_EQ("unpacked", StringField(*unpacked_entry, "source"));
  EXPECT_EQ("unpacked", StringField(*unpacked_entry, "location"));

  const base::DictValue* store_entry =
      FindExtension(*extensions, kStoreExtensionId);
  ASSERT_TRUE(store_entry);
  EXPECT_TRUE(BoolField(*store_entry, "enabled"));
  EXPECT_EQ("store", StringField(*store_entry, "source"));
  EXPECT_EQ("internal", StringField(*store_entry, "location"));

  const base::DictValue* classic_entry =
      FindExtension(*extensions, ::ahoi::extensions::kUboClassicExtensionId);
  ASSERT_TRUE(classic_entry);
  EXPECT_TRUE(BoolField(*classic_entry, "enabled"));
  EXPECT_EQ(::ahoi::extensions::kUboClassicVersion,
            StringField(*classic_entry, "version"));
  EXPECT_EQ("verified_ubo_classic", StringField(*classic_entry, "source"));
  EXPECT_EQ("internal", StringField(*classic_entry, "location"));
}

TEST_F(ExtensionActionsTest, ListNeverAdvertisesAnUnauthorizedClassicCopy) {
  ASSERT_TRUE(registry()->AddEnabled(MakePlainClassic()));

  ControlResult result = List(profile_.get());
  ASSERT_TRUE(result.ok) << result.error_code;
  const base::ListValue* extensions = result.value.FindList("extensions");
  ASSERT_TRUE(extensions);
  const base::DictValue* classic_entry =
      FindExtension(*extensions, ::ahoi::extensions::kUboClassicExtensionId);
  ASSERT_TRUE(classic_entry);
  EXPECT_EQ("internal", StringField(*classic_entry, "source"));
}

TEST_F(ExtensionActionsTest, SetEnabledValidatesItsParameters) {
  ControlParams missing_id;
  missing_id.Set("enabled", true);
  ControlResult result = SetEnabled(profile_.get(), missing_id);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  result = SetEnabled(profile_.get(), EnabledParams("", true));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  ControlParams missing_enabled;
  missing_enabled.Set("extensionId", std::string(kUnknownExtensionId));
  result = SetEnabled(profile_.get(), missing_enabled);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  ControlParams wrong_type;
  wrong_type.Set("extensionId", std::string(kUnknownExtensionId));
  wrong_type.Set("enabled", "true");
  result = SetEnabled(profile_.get(), wrong_type);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);
}

TEST_F(ExtensionActionsTest, SetEnabledReportsUnknownExtensions) {
  ControlResult result =
      SetEnabled(profile_.get(), EnabledParams(kUnknownExtensionId, true));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("not_found", result.error_code);

  result =
      SetEnabled(profile_.get(), EnabledParams(kUnknownExtensionId, false));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("not_found", result.error_code);
}

TEST_F(ExtensionActionsTest, InstallValidatesItsSource) {
  ControlParams missing_source;
  ControlResult result = Install(profile_.get(), missing_source);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  result = Install(profile_.get(), SourceParams("side_load"));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  // A store install names its extension; without one the request is invalid
  // rather than merely unsupported.
  result = Install(profile_.get(), SourceParams("store"));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  ControlParams store = SourceParams("store");
  store.Set("extensionId", std::string(kStoreExtensionId));
  result = Install(profile_.get(), store);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("unsupported", result.error_code);
}

TEST_F(ExtensionActionsTest,
       InstallVerifiedReportsTheExistingAuthorizedInstall) {
  scoped_refptr<const ::extensions::Extension> classic =
      MakeAuthorizedClassic();
  ASSERT_TRUE(registry()->AddEnabled(classic));
  ASSERT_TRUE(registry()->AddReady(classic));

  ControlResult result =
      Install(profile_.get(), SourceParams("verified_ubo_classic"));
  ASSERT_TRUE(result.ok) << result.error_code;
  EXPECT_TRUE(BoolField(result.value, "installed"));
  EXPECT_FALSE(BoolField(result.value, "requiresRestart"));
  EXPECT_EQ("installed", StringField(result.value, "state"));
  EXPECT_EQ(::ahoi::extensions::kUboClassicExtensionId,
            StringField(result.value, "extensionId"));
  EXPECT_EQ("verified_ubo_classic", StringField(result.value, "source"));
}

TEST_F(ExtensionActionsTest,
       InstallVerifiedRequiresRestartWhileClassicIsInactive) {
  // Committed authorization, but the extension is not running in this browser
  // process yet.
  ASSERT_TRUE(registry()->AddDisabled(MakeAuthorizedClassic()));

  ControlResult result =
      Install(profile_.get(), SourceParams("verified_ubo_classic"));
  ASSERT_TRUE(result.ok) << result.error_code;
  EXPECT_TRUE(BoolField(result.value, "installed"));
  EXPECT_TRUE(BoolField(result.value, "requiresRestart"));
}

TEST_F(ExtensionActionsTest, InstallVerifiedRejectsAnUnverifiedClassicCopy) {
  // A package that merely reuses the fixed ID is never re-authorized here; the
  // product path re-verifies a real CRX or reports the conflict.
  ASSERT_TRUE(registry()->AddEnabled(MakePlainClassic()));

  ControlResult result =
      Install(profile_.get(), SourceParams("verified_ubo_classic"));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("unsupported", result.error_code);
}

TEST_F(ExtensionActionsTest, UninstallRequiresConfirmation) {
  ControlParams missing_confirm;
  missing_confirm.Set("extensionId", std::string(kUnknownExtensionId));
  ControlResult result = Uninstall(profile_.get(), missing_confirm);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  result = Uninstall(profile_.get(),
                     UninstallParams(kUnknownExtensionId, /*confirm=*/false));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  result = Uninstall(profile_.get(), UninstallParams("", /*confirm=*/true));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);
}

TEST_F(ExtensionActionsTest, UninstallReportsUnknownExtensions) {
  ControlResult result = Uninstall(
      profile_.get(), UninstallParams(kUnknownExtensionId, /*confirm=*/true));
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("not_found", result.error_code);
}

}  // namespace
}  // namespace ahoi::control
