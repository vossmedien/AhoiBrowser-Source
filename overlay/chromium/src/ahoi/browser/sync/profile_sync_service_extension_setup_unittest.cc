// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/browser_settings_sync_types.h"
#include "ahoi/browser/sync/extension_setup_setting.h"
#include "ahoi/browser/sync/profile_sync_backend.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/sync/profile_sync_ui_bridge.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "chrome/test/base/testing_profile.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

class ExtensionSetupTestBridge final : public ProfileSyncUiBridge {
 public:
  base::WeakPtr<ProfileSyncUiBridge> GetWeakPtrForSync() override {
    return weak_ptr_factory_.GetWeakPtr();
  }

  base::CallbackListSubscription AddTabTreeSnapshotChangedCallback(
      base::RepeatingCallback<void(const tab_tree::TabTreeSnapshot&)>)
      override {
    return {};
  }

  void RequestLocalTabCapture() override {}

  NativeExtensionSetupSnapshot ReadNativeExtensionSetup() override {
    return snapshot_;
  }

  void ApplyNativeExtensionSetup(
      ExtensionRestoreRequest request,
      base::OnceCallback<void(ExtensionRestoreResult)> completion) override {
    requests_.push_back(request);
    if (complete_immediately_) {
      std::move(completion)
          .Run({request.operation_id, request.revision,
                ExtensionRestoreDisposition::kApplied});
    }
  }

  bool ExportTabTreeSnapshot(tab_tree::TabTreeSnapshot*) override {
    return false;
  }

  tab_tree::TabTreeStore::Result ApplySyncedTabTreeSnapshot(
      tab_tree::TabTreeSnapshot) override {
    return tab_tree::TabTreeStore::Result::kOk;
  }

  bool OpenNormalTabFromRemoteCommand(const GURL&,
                                      std::optional<base::Uuid>) override {
    return false;
  }

  bool FocusNormalTabFromRemoteCommand(std::string_view) override {
    return false;
  }

  bool CloseNormalTabFromRemoteCommand(std::string_view) override {
    return false;
  }

  void set_snapshot(NativeExtensionSetupSnapshot snapshot) {
    snapshot_ = std::move(snapshot);
  }

  const std::vector<ExtensionRestoreRequest>& requests() const {
    return requests_;
  }

 private:
  NativeExtensionSetupSnapshot snapshot_;
  bool complete_immediately_ = true;
  std::vector<ExtensionRestoreRequest> requests_;
  base::WeakPtrFactory<ExtensionSetupTestBridge> weak_ptr_factory_{this};
};

}  // namespace

class ProfileSyncServiceExtensionSetupTest : public testing::Test {
 protected:
  std::unique_ptr<TestingProfile> CreateProfile() {
    TestingProfile::Builder builder;
    builder.AddTestingFactory(
        ProfileSyncServiceFactory::GetInstance(),
        base::BindRepeating(
            [](content::BrowserContext*) -> std::unique_ptr<KeyedService> {
              return {};
            }));
    return builder.Build();
  }

  void DrainBackend(ProfileSyncService* service) {
    for (int attempt = 0; attempt < 4; ++attempt) {
      if (!service->backend_.is_null()) {
        service->backend_.FlushPostedTasksForTesting();
      }
      task_environment_.RunUntilIdle();
    }
  }

  void FeedExtensionProjection(ProfileSyncService* service,
                               const PermittedSettingRecord& record) {
    BrowserSettingsProjection projection;
    projection.authorization = base::BindRepeating([] { return true; });
    projection.initial_fetch_complete = false;
    projection.record_authorizations.emplace(record.id,
                                             projection.authorization);
    projection.records.push_back(record);
    service->OnBrowserSettingsRead(service->browser_settings_generation_,
                                   std::move(projection));
    task_environment_.RunUntilIdle();
  }

  PermittedSettingRecord RemoteWebStoreExtension(std::string id) {
    const SyncVersion version{
        .stamp = {
            .physical_time_us = 11644473600000200LL,
            .logical = 1,
            .device_tiebreak = "11111111-1111-4111-8111-111111111111"}};
    auto encoded = EncodeExtensionSetupSetting(
        {.extension_id = std::move(id),
         .source = ExtensionInstallSource::kChromeWebStore,
         .installed = true,
         .enabled = true},
        version);
    CHECK(encoded.has_value());
    SyncRecord normalized = std::move(*encoded);
    std::string error;
    CHECK(NormalizeFieldVersions(&normalized, &error)) << error;
    return std::get<PermittedSettingRecord>(std::move(normalized));
  }

  content::BrowserTaskEnvironment task_environment_{
      content::BrowserTaskEnvironment::TimeSource::MOCK_TIME};
};

TEST_F(ProfileSyncServiceExtensionSetupTest,
       ExtensionSetupSyncDefaultsOnButStaysInactiveWhileSyncOff) {
  auto profile = CreateProfile();
  EXPECT_FALSE(profile->GetPrefs()->GetBoolean(kSyncEnabledPref));
  EXPECT_TRUE(profile->GetPrefs()->GetBoolean(kExtensionSetupSyncEnabledPref));

  ProfileSyncService service(profile.get());
  EXPECT_FALSE(service.sync_enabled());
  EXPECT_TRUE(service.extension_setup_sync_enabled());
  EXPECT_FALSE(service.PublishNativeExtensionUserIntent(
      {.extension_id = std::string(32, 'a'),
       .source = ExtensionInstallSource::kChromeWebStore,
       .installed = true,
       .enabled = true}));

  ASSERT_TRUE(service.SetExtensionSetupSyncEnabled(false));
  EXPECT_FALSE(service.extension_setup_sync_enabled());
  service.Shutdown();
}

TEST_F(ProfileSyncServiceExtensionSetupTest,
       ApplyExtensionSetupDefersUntilNativeInventoryIsComplete) {
  auto profile = CreateProfile();
  ProfileSyncService service(profile.get());
  ExtensionSetupTestBridge bridge;
  service.AttachUiBridge(&bridge);
  service.SetSyncEnabled(true);
  DrainBackend(&service);

  const std::string ext_id(32, 'a');
  const PermittedSettingRecord record = RemoteWebStoreExtension(ext_id);

  // While ExtensionSystem is not ready yet, the projection must not dispatch
  // or latch a stale kPending result for this revision.
  bridge.set_snapshot({.complete = false});
  FeedExtensionProjection(&service, record);
  EXPECT_TRUE(bridge.requests().empty());
  EXPECT_TRUE(service.extension_setup_results().empty());

  // Once native inventory becomes complete, the same revision dispatches
  // cleanly in background mode (user_initiated == false).
  bridge.set_snapshot({.complete = true});
  FeedExtensionProjection(&service, record);
  ASSERT_EQ(1u, bridge.requests().size());
  EXPECT_EQ(ext_id, bridge.requests()[0].desired.extension_id);
  EXPECT_FALSE(bridge.requests()[0].user_initiated);

  service.DetachUiBridge(&bridge);
  service.Shutdown();
}

}  // namespace ahoi::sync
