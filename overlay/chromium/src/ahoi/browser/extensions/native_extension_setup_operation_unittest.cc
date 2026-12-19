// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/extensions/native_extension_setup_operation.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/sync/extension_setup_types.h"
#include "base/functional/bind.h"
#include "base/uuid.h"
#include "chrome/browser/extensions/test_extension_system.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/test/browser_task_environment.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::extensions {
namespace {

using Disposition = sync::ExtensionRestoreDisposition;

constexpr char kValidCwsId[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

sync::ExtensionRestoreRequest MakeRequest(
    sync::ExtensionDesiredConfiguration desired,
    bool user_initiated,
    std::shared_ptr<std::atomic<bool>> authorized) {
  return {
      .desired = std::move(desired),
      .operation_id = base::Uuid::GenerateRandomV4(),
      .revision = "rev-1",
      .user_initiated = user_initiated,
      .authorization = base::BindRepeating(
          [](std::shared_ptr<std::atomic<bool>> flag) {
            return flag->load(std::memory_order_acquire);
          },
          std::move(authorized)),
  };
}

class NativeExtensionSetupOperationTest : public testing::Test {
 protected:
  void SetUp() override {
    profile_ = TestingProfile::Builder().Build();
    auto* system = static_cast<::extensions::TestExtensionSystem*>(
        ::extensions::ExtensionSystem::Get(profile_.get()));
    system->Init();
    system->SetReady();
    task_environment_.RunUntilIdle();
  }

  scoped_refptr<const ::extensions::Extension> AddWebStoreExtension(
      const std::string& id) {
    auto extension =
        ::extensions::ExtensionBuilder("Test CWS Extension")
            .SetID(id)
            .SetLocation(::extensions::mojom::ManifestLocation::kInternal)
            .AddFlags(::extensions::Extension::FROM_WEBSTORE)
            .Build();
    ::extensions::ExtensionRegistrar::Get(profile_.get())
        ->AddExtension(extension);
    return extension;
  }

  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<TestingProfile> profile_;
};

TEST_F(NativeExtensionSetupOperationTest,
       BackgroundMissingWebStoreExtensionStartsSilentInstallWithoutWindow) {
  auto authorized = std::make_shared<std::atomic<bool>>(true);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kValidCwsId,
                   .source = sync::ExtensionInstallSource::kChromeWebStore,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/false, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  // Must not synchronously stop on kNeedsConfirmation; silent CWS download is
  // now in flight without needing an active window.
  EXPECT_FALSE(result.has_value());

  // Destroying the operation cancels the in-flight silent install cleanly.
  operation.reset();
  task_environment_.RunUntilIdle();
  EXPECT_FALSE(result.has_value());
}

TEST_F(NativeExtensionSetupOperationTest,
       UserInitiatedMissingWebStoreExtensionWithoutWindowNeedsConfirmation) {
  auto authorized = std::make_shared<std::atomic<bool>>(true);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kValidCwsId,
                   .source = sync::ExtensionInstallSource::kChromeWebStore,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/true, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(Disposition::kNeedsConfirmation, result->disposition);
}

TEST_F(NativeExtensionSetupOperationTest,
       PinnedUblockClassicNeverRoutesThroughWebStore) {
  auto authorized = std::make_shared<std::atomic<bool>>(true);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kUboClassicExtensionId,
                   .source = sync::ExtensionInstallSource::kPinnedUblockClassic,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/false, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(Disposition::kUnsupported, result->disposition);
}

TEST_F(NativeExtensionSetupOperationTest,
       RevokedAuthorizationCancelsBeforeStartingInstall) {
  auto authorized = std::make_shared<std::atomic<bool>>(false);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kValidCwsId,
                   .source = sync::ExtensionInstallSource::kChromeWebStore,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/false, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(Disposition::kCancelled, result->disposition);
}

TEST_F(NativeExtensionSetupOperationTest,
       EscalatedDisableStillRequiresConfirmationInBackground) {
  AddWebStoreExtension(kValidCwsId);
  auto* registrar = ::extensions::ExtensionRegistrar::Get(profile_.get());
  registrar->DisableExtension(
      kValidCwsId, {::extensions::disable_reason::DISABLE_PERMISSIONS_INCREASE});

  auto authorized = std::make_shared<std::atomic<bool>>(true);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kValidCwsId,
                   .source = sync::ExtensionInstallSource::kChromeWebStore,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/false, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(Disposition::kNeedsConfirmation, result->disposition);
  EXPECT_FALSE(registrar->IsExtensionEnabled(kValidCwsId));
}

TEST_F(NativeExtensionSetupOperationTest,
       OrdinaryUserDisableReEnablesInBackground) {
  AddWebStoreExtension(kValidCwsId);
  auto* registrar = ::extensions::ExtensionRegistrar::Get(profile_.get());
  registrar->DisableExtension(
      kValidCwsId, {::extensions::disable_reason::DISABLE_USER_ACTION});

  auto authorized = std::make_shared<std::atomic<bool>>(true);
  std::optional<sync::ExtensionRestoreResult> result;
  auto operation = CreateNativeExtensionSetupOperation(
      profile_.get(), gfx::NativeWindow(),
      MakeRequest({.extension_id = kValidCwsId,
                   .source = sync::ExtensionInstallSource::kChromeWebStore,
                   .installed = true,
                   .enabled = true},
                  /*user_initiated=*/false, authorized),
      base::BindOnce(
          [](std::optional<sync::ExtensionRestoreResult>* out,
             sync::ExtensionRestoreResult r) { *out = std::move(r); },
          &result));

  operation->Start();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(Disposition::kApplied, result->disposition);
  EXPECT_TRUE(registrar->IsExtensionEnabled(kValidCwsId));
}

}  // namespace
}  // namespace ahoi::extensions
