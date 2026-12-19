// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/browser_setting_catalog.h"
#include "ahoi/browser/sync/browser_settings_sync_types.h"
#include "ahoi/browser/sync/profile_sync_backend.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_model.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/browser/sync/sync_store.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/time/time.h"
#include "chrome/test/base/testing_profile.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

// Keep sync unit tests free of browser/ui layer includes; values mirror
// ahoi/browser/ui/appearance/sidebar_density.h.
constexpr char kSidebarDensitySettingId[] = "ahoi.appearance.sidebar_density";
constexpr int kCompactDensity = 0;
constexpr int kStandardDensity = 1;
constexpr int kComfortableDensity = 2;

}  // namespace

class ProfileSyncServiceSettingsTest : public testing::Test {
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

  void DrainBackendRunner(ProfileSyncService* service) {
    base::RunLoop run_loop;
    service->backend_task_runner_->PostTaskAndReply(
        FROM_HERE, base::DoNothing(), run_loop.QuitClosure());
    run_loop.Run();
    task_environment_.RunUntilIdle();
  }

  static void ReadStoredSettingOnBackend(
      base::Uuid id,
      std::optional<PermittedSettingRecord>* out,
      const ProfileSyncBackend& backend) {
    if (!backend.store_) {
      return;
    }
    SyncRecord record;
    if (backend.store_->GetRecord(EntityType::kPermittedSetting, id,
                                  &record) == SyncStore::Result::kOk) {
      *out = std::get<PermittedSettingRecord>(std::move(record));
    }
  }

  static void ReadPendingOutboxCountOnBackend(
      int64_t* out,
      const ProfileSyncBackend& backend) {
    if (backend.store_) {
      *out = backend.store_->PendingOutboxCount();
    }
  }

  std::optional<PermittedSettingRecord> ReadStoredSetting(
      ProfileSyncService* service,
      std::string_view setting_id) {
    std::optional<PermittedSettingRecord> result;
    const base::Uuid record_id = BrowserSettingRecordId(setting_id);
    service->backend_.PostTaskWithThisObject(base::BindOnce(
        &ProfileSyncServiceSettingsTest::ReadStoredSettingOnBackend, record_id,
        &result));
    service->backend_.FlushPostedTasksForTesting();
    return result;
  }

  int64_t PendingOutboxCount(ProfileSyncService* service) {
    int64_t count = -1;
    service->backend_.PostTaskWithThisObject(base::BindOnce(
        &ProfileSyncServiceSettingsTest::ReadPendingOutboxCountOnBackend,
        &count));
    service->backend_.FlushPostedTasksForTesting();
    return count;
  }

  void DeliverRemoteSetting(ProfileSyncService* service,
                            PermittedSettingRecord record,
                            std::string change_token) {
    SyncRecord normalized = std::move(record);
    std::string error;
    ASSERT_TRUE(NormalizeFieldVersions(&normalized, &error)) << error;
    std::string payload;
    ASSERT_TRUE(SerializeRecord(normalized, &payload));
    const auto& setting = std::get<PermittedSettingRecord>(normalized);
    ProviderBatch batch;
    batch.next_change_token = std::move(change_token);
    batch.changes.push_back(SyncChange{
        .mutation_id = "remote:" + batch.next_change_token + ":" +
                       setting.id.AsLowercaseString(),
        .entity_type = EntityType::kPermittedSetting,
        .entity_id = setting.id,
        .kind = ChangeKind::kUpsert,
        .version = setting.version,
        .payload = std::move(payload)});
    service->ApplyRemoteBatch(std::move(batch));
    DrainBackend(service);
  }

  std::optional<PermittedSettingRecord> PendingIntent(
      const TestingProfile& profile,
      std::string_view setting_id) {
    const std::string* payload =
        profile.GetPrefs()
            ->GetDict(kBrowserSettingIntentsPref)
            .FindString(setting_id);
    SyncRecord record;
    if (!payload || !DeserializeRecord(EntityType::kPermittedSetting, *payload,
                                       &record)) {
      return std::nullopt;
    }
    return std::get<PermittedSettingRecord>(std::move(record));
  }

  bool SyncTimerRunning(const ProfileSyncService& service) const {
    return service.browser_setting_sync_timer_.IsRunning();
  }

  void RevokeForAccountTransition(ProfileSyncService* service) {
    service->RevokeBrowserSettingsConsentForAccountTransition();
  }

  bool HasSettingConsent(const ProfileSyncService& service,
                         std::string_view setting_id) const {
    auto auth = service.browser_setting_consent_->Capture(
        BrowserSettingRecordId(setting_id));
    return auth && auth.Run();
  }

  content::BrowserTaskEnvironment task_environment_{
      content::BrowserTaskEnvironment::TimeSource::MOCK_TIME};
};

TEST_F(ProfileSyncServiceSettingsTest,
       BrowserSettingsSyncDefaultsOnWhenSyncEnabledAndIsRevocable) {
  auto profile = CreateProfile();
  EXPECT_FALSE(profile->GetPrefs()->GetBoolean(kSyncEnabledPref));

  ProfileSyncService service(profile.get());
  EXPECT_FALSE(service.sync_enabled());
  const auto supported = service.supported_setting_ids();
  ASSERT_FALSE(supported.empty());
  EXPECT_TRUE(std::ranges::contains(supported,
                                    std::string(kSidebarDensitySettingId)));
  EXPECT_EQ(supported.size(), service.permitted_setting_ids().size());

  // While global Sync is off, local pref edits never create a Sync store.
  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  task_environment_.RunUntilIdle();
  EXPECT_FALSE(base::PathExists(profile->GetPath().AppendASCII("Ahoi Sync")));

  // Opting out of one setting preserves all remaining defaults.
  ASSERT_TRUE(
      service.SetPermittedSettingSyncEnabled(kSidebarDensitySettingId, false));
  EXPECT_FALSE(std::ranges::contains(service.permitted_setting_ids(),
                                     std::string(kSidebarDensitySettingId)));
  EXPECT_EQ(supported.size() - 1u, service.permitted_setting_ids().size());

  // Turning the category off revokes all settings persistently.
  ASSERT_TRUE(service.SetBrowserSettingsSyncEnabled(false));
  EXPECT_TRUE(service.permitted_setting_ids().empty());

  service.SetSyncEnabled(true);
  DrainBackend(&service);
  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId,
                                  kComfortableDensity);
  DrainBackend(&service);
  EXPECT_FALSE(ReadStoredSetting(&service, kSidebarDensitySettingId));

  service.Shutdown();
}

TEST_F(ProfileSyncServiceSettingsTest,
       SidebarDensityRoundTripCompactStandardComfortableWithoutEchoLoop) {
  auto profile_a = CreateProfile();
  auto profile_b = CreateProfile();
  ProfileSyncService service_a(profile_a.get());
  ProfileSyncService service_b(profile_b.get());
  service_a.SetSyncEnabled(true);
  service_b.SetSyncEnabled(true);
  DrainBackend(&service_a);
  DrainBackend(&service_b);

  int b_density_notifications = 0;
  PrefChangeRegistrar b_observer;
  b_observer.Init(profile_b->GetPrefs());
  b_observer.Add(
      kSidebarDensitySettingId,
      base::BindRepeating([](int* count) { ++*count; },
                          &b_density_notifications));

  const int64_t b_initial_outbox = PendingOutboxCount(&service_b);

  // Mac A switches Tab-Abstaende -> Kompakt (0).
  profile_a->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  DrainBackend(&service_a);
  EXPECT_TRUE(SyncTimerRunning(service_a));
  task_environment_.FastForwardBy(base::Milliseconds(200));
  DrainBackend(&service_a);
  EXPECT_FALSE(SyncTimerRunning(service_a));

  const auto compact_record =
      ReadStoredSetting(&service_a, kSidebarDensitySettingId);
  ASSERT_TRUE(compact_record.has_value());
  EXPECT_EQ("0", compact_record->value_json);

  // Mac B receives the remote record and applies Kompakt live without echo.
  DeliverRemoteSetting(&service_b, *compact_record, "tok-compact");
  EXPECT_EQ(kCompactDensity,
            profile_b->GetPrefs()->GetInteger(kSidebarDensitySettingId));
  EXPECT_EQ(1, b_density_notifications);
  EXPECT_FALSE(PendingIntent(*profile_b, kSidebarDensitySettingId));
  EXPECT_EQ(b_initial_outbox, PendingOutboxCount(&service_b));

  // Re-delivering the same state must neither re-notify nor echo.
  DeliverRemoteSetting(&service_b, *compact_record, "tok-compact-dup");
  EXPECT_EQ(1, b_density_notifications);
  EXPECT_EQ(b_initial_outbox, PendingOutboxCount(&service_b));

  // Mac B changes to Grosszuegig (2) -> syncs back to Mac A cleanly.
  profile_b->GetPrefs()->SetInteger(kSidebarDensitySettingId,
                                    kComfortableDensity);
  DrainBackend(&service_b);
  const auto comfortable_record =
      ReadStoredSetting(&service_b, kSidebarDensitySettingId);
  ASSERT_TRUE(comfortable_record.has_value());
  EXPECT_EQ("2", comfortable_record->value_json);
  EXPECT_GT(comfortable_record->version, compact_record->version);

  DeliverRemoteSetting(&service_a, *comfortable_record, "tok-comfortable");
  EXPECT_EQ(kComfortableDensity,
            profile_a->GetPrefs()->GetInteger(kSidebarDensitySettingId));
  EXPECT_FALSE(PendingIntent(*profile_a, kSidebarDensitySettingId));

  // Mac A resets to Standard (ClearPref -> "null") -> Mac B returns to Standard.
  profile_a->GetPrefs()->ClearPref(kSidebarDensitySettingId);
  DrainBackend(&service_a);
  const auto reset_record =
      ReadStoredSetting(&service_a, kSidebarDensitySettingId);
  ASSERT_TRUE(reset_record.has_value());
  EXPECT_EQ("null", reset_record->value_json);
  EXPECT_GT(reset_record->version, comfortable_record->version);

  DeliverRemoteSetting(&service_b, *reset_record, "tok-reset");
  EXPECT_EQ(kStandardDensity,
            profile_b->GetPrefs()->GetInteger(kSidebarDensitySettingId));
  EXPECT_EQ(nullptr,
            profile_b->GetPrefs()->GetUserPrefValue(kSidebarDensitySettingId));
  EXPECT_FALSE(PendingIntent(*profile_b, kSidebarDensitySettingId));

  service_a.Shutdown();
  service_b.Shutdown();
}

TEST_F(ProfileSyncServiceSettingsTest,
       LastWriteWinsRejectsOlderRemoteSettingOverNewerLocalChange) {
  auto profile = CreateProfile();
  ProfileSyncService service(profile.get());
  service.SetSyncEnabled(true);
  DrainBackend(&service);

  // Local change to Kompakt (0) gets a current HLC timestamp.
  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  DrainBackend(&service);
  const auto local_record =
      ReadStoredSetting(&service, kSidebarDensitySettingId);
  ASSERT_TRUE(local_record.has_value());
  ASSERT_EQ("0", local_record->value_json);

  // Stale remote record with an older timestamp must NOT overwrite Kompakt.
  PermittedSettingRecord stale_remote{
      .id = BrowserSettingRecordId(kSidebarDensitySettingId),
      .setting_id = kSidebarDensitySettingId,
      .value_json = "2",
      .version = {.stamp = {
          .physical_time_us = local_record->version.stamp.physical_time_us - 10,
          .logical = 0,
          .device_tiebreak = "11111111-1111-4111-8111-111111111111"}}};
  DeliverRemoteSetting(&service, std::move(stale_remote), "tok-stale");
  EXPECT_EQ(kCompactDensity,
            profile->GetPrefs()->GetInteger(kSidebarDensitySettingId));

  // Newer remote record with a higher timestamp MUST apply live.
  PermittedSettingRecord newer_remote{
      .id = BrowserSettingRecordId(kSidebarDensitySettingId),
      .setting_id = kSidebarDensitySettingId,
      .value_json = "2",
      .version = {.stamp = {
          .physical_time_us = local_record->version.stamp.physical_time_us + 10,
          .logical = 0,
          .device_tiebreak = "11111111-1111-4111-8111-111111111111"}}};
  DeliverRemoteSetting(&service, std::move(newer_remote), "tok-newer");
  EXPECT_EQ(kComfortableDensity,
            profile->GetPrefs()->GetInteger(kSidebarDensitySettingId));

  service.Shutdown();
}

TEST_F(ProfileSyncServiceSettingsTest,
       DeviceLocalAndSensitivePrefsAreExcludedFromCatalog) {
  constexpr std::string_view kExcluded[] = {
      "ahoi.control.enabled",
      "ahoi.control.tokens",
      "ahoi.control.silent_extension_install",
      "ahoi.sync.enabled",
      "ahoi.sync.device_id",
      "ahoi.sync.device_display_name",
      "ahoi.sync.remote_control.enabled",
      "ahoi.sync.remote_control.approved_public_keys",
      "ahoi.http_auth.credential_metadata",
      "ahoi.appearance.background_motion",
      "ahoi.appearance.favorites_by_workspace",
      "ahoi.sidebar.presentation_mode",
      "ahoi.privacy.origin_modes",
      "ahoi.session.website_session_bindings",
      "ahoi.developer_profiles",
      "download.default_directory",
      "browser.window_placement",
  };
  for (std::string_view id : kExcluded) {
    SCOPED_TRACE(std::string(id));
    EXPECT_EQ(nullptr, FindBrowserSetting(id));
    EXPECT_FALSE(ValidateBrowserSettingValue(id, base::Value(true)));
    EXPECT_FALSE(ValidateBrowserSettingValue(id, base::Value(0)));
    EXPECT_FALSE(ValidateBrowserSettingValue(id, base::Value("x")));
    PermittedSettingRecord record{
        .id = BrowserSettingRecordId(id),
        .setting_id = std::string(id),
        .value_json = "true"};
    EXPECT_FALSE(IsPortableBrowserSetting(record));
  }
}

TEST_F(ProfileSyncServiceSettingsTest,
       RapidLocalDensityChangesCoalesceToLatestValue) {
  auto profile = CreateProfile();
  ProfileSyncService service(profile.get());
  service.SetSyncEnabled(true);
  DrainBackend(&service);

  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId,
                                  kComfortableDensity);
  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  DrainBackend(&service);

  const auto stored = ReadStoredSetting(&service, kSidebarDensitySettingId);
  ASSERT_TRUE(stored.has_value());
  EXPECT_EQ("0", stored->value_json);

  service.Shutdown();
}

TEST_F(ProfileSyncServiceSettingsTest,
       DirectOptOutFromUntouchedDefaultPersistsAcrossServiceRestart) {
  auto profile = CreateProfile();
  {
    ProfileSyncService service(profile.get());
    service.SetSyncEnabled(true);
    DrainBackend(&service);
    ASSERT_FALSE(service.permitted_setting_ids().empty());
    ASSERT_TRUE(HasSettingConsent(service, kSidebarDensitySettingId));

    // Direct opt-out from untouched default (was_default == true).
    ASSERT_TRUE(service.SetBrowserSettingsSyncEnabled(false));
    EXPECT_TRUE(service.permitted_setting_ids().empty());
    EXPECT_FALSE(HasSettingConsent(service, kSidebarDensitySettingId));

    profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
    DrainBackend(&service);
    EXPECT_FALSE(ReadStoredSetting(&service, kSidebarDensitySettingId));
    service.Shutdown();
    DrainBackendRunner(&service);
  }

  // Reopening ProfileSyncService on the same profile must preserve opt-out.
  ProfileSyncService restarted(profile.get());
  DrainBackend(&restarted);
  EXPECT_TRUE(restarted.permitted_setting_ids().empty());
  EXPECT_FALSE(HasSettingConsent(restarted, kSidebarDensitySettingId));

  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId,
                                  kComfortableDensity);
  DrainBackend(&restarted);
  EXPECT_FALSE(ReadStoredSetting(&restarted, kSidebarDensitySettingId));
  restarted.Shutdown();
}

TEST_F(ProfileSyncServiceSettingsTest,
       AccountTransitionRevocationFromDefaultClearsAllCategoriesFailClosed) {
  auto profile = CreateProfile();
  ProfileSyncService service(profile.get());
  service.SetSyncEnabled(true);
  DrainBackend(&service);
  ASSERT_FALSE(service.permitted_setting_ids().empty());
  ASSERT_TRUE(service.extension_setup_sync_enabled());
  ASSERT_TRUE(HasSettingConsent(service, kSidebarDensitySettingId));

  RevokeForAccountTransition(&service);
  EXPECT_TRUE(service.permitted_setting_ids().empty());
  EXPECT_FALSE(service.extension_setup_sync_enabled());
  EXPECT_FALSE(service.extension_settings_sync_enabled());
  EXPECT_FALSE(HasSettingConsent(service, kSidebarDensitySettingId));
  EXPECT_FALSE(SyncTimerRunning(service));

  profile->GetPrefs()->SetInteger(kSidebarDensitySettingId, kCompactDensity);
  DrainBackend(&service);
  EXPECT_FALSE(ReadStoredSetting(&service, kSidebarDensitySettingId));
  service.Shutdown();
}

}  // namespace ahoi::sync
