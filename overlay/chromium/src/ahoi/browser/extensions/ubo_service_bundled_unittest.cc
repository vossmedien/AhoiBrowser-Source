// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <utility>

#include "ahoi/browser/extensions/ubo_authorization.h"
#include "ahoi/browser/extensions/ubo_bundled_state.h"
#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "ahoi/browser/extensions/ubo_service_unittest_support.h"
#include "base/functional/bind.h"
#include "chrome/browser/extensions/test_extension_system.h"
#include "chrome/test/base/testing_profile.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/common/extension.h"
#include "extensions/common/permissions/permissions_data.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::extensions {
namespace {

using test_support::FakeNetworkClient;
using test_support::UboServiceTest;

class UboServiceBundledTest : public UboServiceTest {
 protected:
  void SetUp() override {
    UboServiceTest::SetUp();
    if (!IsUboClassicEnabled()) {
      GTEST_SKIP() << "uBO Classic is not built in this configuration";
    }
  }

  void SetExtensionSystemReady() {
    static_cast<::extensions::TestExtensionSystem*>(
        ::extensions::ExtensionSystem::Get(profile_.get()))
        ->SetReady();
    task_environment_.RunUntilIdle();
  }
};

// Unit tests run without --test-type. The service the profile itself gets
// must still leave the real package in the app bundle alone.
TEST_F(UboServiceBundledTest, TestingProfileNeverStartsTheBundledInstall) {
  UboService *service = UboServiceFactory::GetForProfile(profile_.get());
  ASSERT_TRUE(service);
  SetExtensionSystemReady();
  EXPECT_FALSE(service->IsBundledInstallPending());
  EXPECT_NE(UboBundledState::kInstalling, service->status().bundled);
  EXPECT_FALSE(ReadUboBundledHandled(*profile_->GetPrefs()));
  EXPECT_FALSE(::extensions::ExtensionRegistry::Get(profile_.get())
                   ->GetInstalledExtension(kUboClassicExtensionId));
}

// AK6: a manipulated package in the app bundle is rejected by the unchanged
// verifier; nothing is installed and the settings page shows the error.
TEST_F(UboServiceBundledTest, TamperedBundledPackageIsRejected) {
  int verifications = 0;
  auto verifier = base::BindRepeating(
      [](int* count, const UboCatalogEntry&, const base::FilePath&) {
        ++*count;
        return base::expected<VerifiedUboPackage, UboVerificationError>(
            base::unexpected(UboVerificationError::kPackageHashMismatch));
      },
      &verifications);
  auto service = MakeService(std::make_unique<FakeNetworkClient>(),
                             GetProductionUboProductConfig(),
                             std::move(verifier));
  service->SetBundledPackagePathForTesting(package_path_);
  // The decision waits for the extension system; navigations wait meanwhile.
  EXPECT_TRUE(service->IsBundledInstallPending());

  SetExtensionSystemReady();

  EXPECT_EQ(1, verifications);
  EXPECT_FALSE(service->IsBundledInstallPending());
  EXPECT_EQ(UboBundledState::kRejected, service->status().bundled);
  EXPECT_EQ(UboServiceError::kInvalidPackage, service->status().error);
  EXPECT_FALSE(::extensions::ExtensionRegistry::Get(profile_.get())
                   ->GetInstalledExtension(kUboClassicExtensionId));
  EXPECT_FALSE(ReadUboBundledHandled(*profile_->GetPrefs()));
}

// A missing package in the app bundle never falls back to a download.
TEST_F(UboServiceBundledTest, MissingBundledPackageDownloadsNothing) {
  auto network = std::make_unique<FakeNetworkClient>();
  FakeNetworkClient* network_ptr = network.get();
  auto service =
      MakeService(std::move(network), GetProductionUboProductConfig());
  service->SetBundledPackagePathForTesting(
      package_path_.AddExtension(FILE_PATH_LITERAL("missing")));

  SetExtensionSystemReady();

  EXPECT_EQ(UboBundledState::kMissing, service->status().bundled);
  EXPECT_EQ(0, network_ptr->package_fetches);
  EXPECT_EQ(0, network_ptr->catalog_fetches);
}

// AK4: the user's removal is remembered and blocks the preinstall; a
// rolled-back install is not the user's removal.
TEST_F(UboServiceBundledTest, UserRemovalIsRememberedRollbackIsNot) {
  auto service = MakeService(std::make_unique<FakeNetworkClient>(),
                             GetProductionUboProductConfig());
  service->SetBundledPackagePathForTesting(
      package_path_.AddExtension(FILE_PATH_LITERAL("missing")));
  SetExtensionSystemReady();
  auto* registry = ::extensions::ExtensionRegistry::Get(profile_.get());
  scoped_refptr<const ::extensions::Extension> classic =
      PinnedBootstrapExtension();

  ASSERT_TRUE(registry->AddEnabled(classic));
  ASSERT_TRUE(registry->RemoveEnabled(classic->id()));
  registry->TriggerOnUninstalled(
      classic.get(), ::extensions::UNINSTALL_REASON_INSTALL_CANCELED);
  EXPECT_FALSE(ReadUboBundledUserRemoved(*profile_->GetPrefs()));

  ASSERT_TRUE(registry->AddEnabled(classic));
  ASSERT_TRUE(registry->RemoveEnabled(classic->id()));
  registry->TriggerOnUninstalled(classic.get(),
                                 ::extensions::UNINSTALL_REASON_USER_INITIATED);
  EXPECT_TRUE(ReadUboBundledUserRemoved(*profile_->GetPrefs()));

  // A later start of the profile leaves it removed.
  auto later = MakeService(std::make_unique<FakeNetworkClient>(),
                           GetProductionUboProductConfig());
  task_environment_.RunUntilIdle();
  EXPECT_FALSE(later->IsBundledInstallPending());
  EXPECT_EQ(UboBundledState::kUserRemoved, later->status().bundled);
}

// Ahoi Sync repeating a removal from another device is the user's removal
// too; the user's own later install replaces it.
TEST_F(UboServiceBundledTest, SyncRemovalIsRememberedOwnInstallClearsIt) {
  auto service = MakeService(std::make_unique<FakeNetworkClient>(),
                             GetProductionUboProductConfig());
  service->SetBundledPackagePathForTesting(
      package_path_.AddExtension(FILE_PATH_LITERAL("missing")));
  SetExtensionSystemReady();
  auto* registry = ::extensions::ExtensionRegistry::Get(profile_.get());
  scoped_refptr<const ::extensions::Extension> classic =
      PinnedBootstrapExtension();

  ASSERT_TRUE(registry->AddEnabled(classic));
  ASSERT_TRUE(registry->RemoveEnabled(classic->id()));
  registry->TriggerOnUninstalled(classic.get(),
                                 ::extensions::UNINSTALL_REASON_SYNC);
  EXPECT_TRUE(ReadUboBundledUserRemoved(*profile_->GetPrefs()));

  ASSERT_TRUE(registry->AddEnabled(classic));
  registry->TriggerOnInstalled(classic.get(), /*is_update=*/false);
  EXPECT_FALSE(ReadUboBundledUserRemoved(*profile_->GetPrefs()));
  EXPECT_NE(UboBundledState::kUserRemoved, service->status().bundled);
}

// Returning from an OSS/disabled build (enable_ahoi_ubo_classic = false)
// leaves the previously bundled 1.74.0 copy disabled with
// DISABLE_UNSUPPORTED_MANIFEST_VERSION and its local authorization cleared.
// Re-verifying the bundled CRX and installed copy must re-commit authorization
// and re-enable it cleanly instead of trapping the profile in kConflict.
TEST_F(UboServiceBundledTest, ReauthorizesAndReenablesAfterDisabledBuild) {
  auto* system = static_cast<::extensions::TestExtensionSystem*>(
      ::extensions::ExtensionSystem::Get(profile_.get()));
  system->Init();
  auto* registry = ::extensions::ExtensionRegistry::Get(profile_.get());
  auto* ext_prefs = ::extensions::ExtensionPrefs::Get(profile_.get());
  scoped_refptr<const ::extensions::Extension> classic =
      PinnedBootstrapExtension();
  // The browser binds a loaded extension to its Profile; the registry does not.
  classic->permissions_data()->SetContextId(
      ::extensions::util::GetBrowserContextId(profile_.get()));
  ASSERT_TRUE(registry->AddDisabled(classic));
  ext_prefs->AddDisableReason(
      kUboClassicExtensionId,
      ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION);
  WriteUboBundledHandled(profile_->GetPrefs(), /*notice_pending=*/false);
  ASSERT_FALSE(ReadCommittedUboAuthorization(*profile_->GetPrefs()).has_value());

  int verifications = 0;
  auto verifier = base::BindRepeating(
      [](int* count, const UboCatalogEntry& entry, const base::FilePath&) {
        ++*count;
        return base::expected<VerifiedUboPackage, UboVerificationError>(
            VerifiedUboPackage{
                .extension_id = entry.extension_id,
                .package_sha256 = entry.package_sha256,
                .crx_public_key_sha256 = entry.crx_public_key_sha256});
      },
      &verifications);
  auto service = MakeService(std::make_unique<FakeNetworkClient>(),
                             GetProductionUboProductConfig(),
                             std::move(verifier));
  service->SetBundledPackagePathForTesting(package_path_);
  SetExtensionSystemReady();

  EXPECT_EQ(1, verifications);
  EXPECT_FALSE(service->IsBundledInstallPending());
  EXPECT_TRUE(service->status().authorized);
  EXPECT_EQ(UboBundledState::kInstalled, service->status().bundled);
  EXPECT_EQ(UboServiceState::kUpToDate, service->status().state);
  EXPECT_EQ(UboServiceError::kNone, service->status().error);
  EXPECT_TRUE(ReadCommittedUboAuthorization(*profile_->GetPrefs()).has_value());
  EXPECT_FALSE(ext_prefs->HasDisableReason(
      kUboClassicExtensionId,
      ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION));
  EXPECT_TRUE(registry->enabled_extensions().Contains(kUboClassicExtensionId));
}

// Re-authorization must remain fail-closed when the installed copy does not
// match the pinned public key / version, even if handled_version is set.
TEST_F(UboServiceBundledTest, ReauthorizationRejectsMismatchedInstalledCopy) {
  auto* system = static_cast<::extensions::TestExtensionSystem*>(
      ::extensions::ExtensionSystem::Get(profile_.get()));
  system->Init();
  auto* registry = ::extensions::ExtensionRegistry::Get(profile_.get());
  auto* ext_prefs = ::extensions::ExtensionPrefs::Get(profile_.get());
  // Extension() uses a different key and version than the pinned 1.74.0 copy.
  scoped_refptr<const ::extensions::Extension> foreign =
      Extension(kUboClassicVersion);
  ASSERT_TRUE(registry->AddDisabled(foreign));
  ext_prefs->AddDisableReason(
      kUboClassicExtensionId,
      ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION);
  WriteUboBundledHandled(profile_->GetPrefs(), /*notice_pending=*/false);

  auto service = MakeService(std::make_unique<FakeNetworkClient>(),
                             GetProductionUboProductConfig());
  service->SetBundledPackagePathForTesting(package_path_);
  SetExtensionSystemReady();

  EXPECT_FALSE(service->status().authorized);
  EXPECT_EQ(UboBundledState::kConflict, service->status().bundled);
  EXPECT_FALSE(ReadCommittedUboAuthorization(*profile_->GetPrefs()).has_value());
  EXPECT_TRUE(ext_prefs->HasDisableReason(
      kUboClassicExtensionId,
      ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION));
  EXPECT_TRUE(registry->disabled_extensions().Contains(kUboClassicExtensionId));
}

}  // namespace
}  // namespace ahoi::extensions
