// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/sync/profile_sync_ui_bridge.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "chrome/test/base/testing_profile.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

class SharedCaptureTestBridge final : public ProfileSyncUiBridge {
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

  void RequestSharedTabCapture(uint64_t generation) override {
    ++shared_capture_request_count_;
    last_shared_capture_generation_ = generation;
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

  int shared_capture_request_count() const {
    return shared_capture_request_count_;
  }
  uint64_t last_shared_capture_generation() const {
    return last_shared_capture_generation_;
  }

 private:
  int shared_capture_request_count_ = 0;
  uint64_t last_shared_capture_generation_ = 0;
  base::WeakPtrFactory<SharedCaptureTestBridge> weak_ptr_factory_{this};
};

}  // namespace

class ProfileSyncServiceSharedCaptureTest : public testing::Test {
 protected:
  std::unique_ptr<TestingProfile> CreateProfile() {
    TestingProfile::Builder builder;
    // The test owns the one service; an eager keyed service would race it for
    // the database's exclusive lock.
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

  void CheckPeerRefresh(ProfileSyncService& service) {
    auto& transport = service.transport_status_;
    transport.enabled = true;
    transport.provider_available = true;
    transport.key_setup_issue.clear();
    auto& snapshot = service.snapshot_;
    auto delay = [&] {
      service.ScheduleAutomaticSync();
      return service.sync_timer_.GetCurrentDelay();
    };
    const auto now = base::Time::Now();
    snapshot.sessions = {{.device_id = service.local_device_id(),
                          .last_seen = now}};
    EXPECT_EQ(delay(), base::Minutes(5));
    auto& peer = snapshot.sessions.front();
    peer.device_id = base::Uuid::GenerateRandomV4();
    EXPECT_EQ(delay(), base::Seconds(30));
    snapshot.remote_tabs = {{.last_active = now, .selected_in_window = true}};
    EXPECT_EQ(delay(), base::Seconds(5));
    // A pending retry runs when it is due, neither earlier nor at the next
    // five-minute check.
    transport.retry.next_attempt = now + base::Minutes(1);
    EXPECT_LE(delay(), base::Minutes(1));
    EXPECT_GT(delay(), base::Seconds(50));
    transport.retry = {};
    // A device that quit is often only restarting, but not forever.
    peer.active = false;
    EXPECT_EQ(delay(), base::Seconds(30));
    service.last_live_peer_ -= base::Minutes(16);
    EXPECT_EQ(delay(), base::Minutes(5));
    peer.active = true;
    peer.last_seen = now - base::Hours(1);
    EXPECT_EQ(delay(), base::Minutes(5));
    peer.last_seen = now;
    EXPECT_EQ(delay(), base::Seconds(5));
    SyncStateSnapshot update;
    update.transport = transport;
    update.device_tabs = snapshot;
    service.SyncNow();
    service.OnBackendState(update);
    EXPECT_EQ(service.sync_timer_.GetCurrentDelay(), base::Minutes(5));
    service.OnSyncCompleted(std::nullopt);
    service.OnBackendState(update);
    EXPECT_EQ(service.sync_timer_.GetCurrentDelay(), base::Minutes(5));
    service.OnSyncCompleted(update);
    EXPECT_EQ(service.sync_timer_.GetCurrentDelay(), base::Seconds(5));
    service.SetSyncEnabled(false);
    EXPECT_FALSE(service.sync_timer_.IsRunning());
  }

  void PrepareCaptureTimer(ProfileSyncService& service) {
    service.publish_timer_.Stop();
    service.shared_tab_state_.write_allowed = true;
    service.registered_window_keys_.insert("window-1");
  }

  // Waiting for the next capture of a remaining window, or closing now.
  void CheckDetachedWindows(ProfileSyncService& service) {
    PrepareCaptureTimer(service);
    service.registered_window_keys_.insert("window-2");
    service.RemoveWindowTabs("window-2");
    EXPECT_TRUE(service.pending_detached_window_closes_.contains("window-2"));
    EXPECT_TRUE(service.detached_window_closes_in_flight_.empty());
    EXPECT_TRUE(service.publish_timer_.IsRunning());
    service.RemoveWindowTabs("window-1");
    EXPECT_EQ(2u, service.detached_window_closes_in_flight_.size());
    // The same window attaches again before the answer arrives.
    service.RequestSharedTabCapture("window-1");
    EXPECT_FALSE(service.pending_detached_window_closes_.contains("window-1"));
  }

  content::BrowserTaskEnvironment task_environment_{
      content::BrowserTaskEnvironment::TimeSource::MOCK_TIME};
};

TEST_F(ProfileSyncServiceSharedCaptureTest,
       SharedTabCaptureUsesBoundedLeadingCoalescingDelay) {
  std::unique_ptr<TestingProfile> profile = CreateProfile();
  profile->GetPrefs()->SetBoolean(kSyncEnabledPref, true);
  ProfileSyncService service(profile.get());
  SharedCaptureTestBridge bridge;
  service.AttachUiBridge(&bridge);
  DrainBackend(&service);

  // Isolate scheduling from capability negotiation. This test asserts the UI
  // sequence contract only. The backend still owns whether a capture can
  // write shared rows.
  PrepareCaptureTimer(service);
  service.RequestSharedTabCapture("window-1");
  task_environment_.FastForwardBy(base::Milliseconds(40));
  service.RequestSharedTabCapture("window-1");
  task_environment_.FastForwardBy(base::Milliseconds(9));
  EXPECT_EQ(0, bridge.shared_capture_request_count());

  task_environment_.FastForwardBy(base::Milliseconds(1));
  EXPECT_EQ(1, bridge.shared_capture_request_count());
  EXPECT_GT(bridge.last_shared_capture_generation(), 0u);

  service.DetachUiBridge(&bridge);
  service.Shutdown();
}

TEST_F(ProfileSyncServiceSharedCaptureTest,
       ClosedWindowWaitsForTheNextCaptureOfARemainingWindow) {
  auto profile = CreateProfile();
  profile->GetPrefs()->SetBoolean(kSyncEnabledPref, true);
  ProfileSyncService service(profile.get());
  SharedCaptureTestBridge bridge;
  service.AttachUiBridge(&bridge);
  DrainBackend(&service);
  CheckDetachedWindows(service);
  service.DetachUiBridge(&bridge);
  service.Shutdown();
}

TEST_F(ProfileSyncServiceSharedCaptureTest, FasterOnlyWithLivePeerAndConsent) {
  auto profile = CreateProfile();
  profile->GetPrefs()->SetBoolean(kSyncEnabledPref, true);
  ProfileSyncService service(profile.get());
  SharedCaptureTestBridge bridge;
  service.AttachUiBridge(&bridge);
  DrainBackend(&service);
  CheckPeerRefresh(service);
  service.DetachUiBridge(&bridge);
  service.Shutdown();
}

TEST_F(ProfileSyncServiceSharedCaptureTest, ActivationRefreshIsProfileBounded) {
  auto profile = CreateProfile();
  profile->GetPrefs()->SetBoolean(kSyncEnabledPref, true);
  ProfileSyncService service(profile.get());
  DrainBackend(&service);
  ASSERT_TRUE(service.initialized());
  EXPECT_TRUE(service.RefreshTabsOnActivation());
  EXPECT_FALSE(service.RefreshTabsOnActivation());
  // Waking up refreshes at once and starts the same cooldown.
  task_environment_.FastForwardBy(base::Seconds(5));
  service.OnResume();
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_FALSE(service.RefreshTabsOnActivation());
  task_environment_.FastForwardBy(base::Seconds(15));
  EXPECT_TRUE(service.RefreshTabsOnActivation());
  service.SetSyncEnabled(false);
  task_environment_.FastForwardBy(base::Seconds(16));
  EXPECT_FALSE(service.RefreshTabsOnActivation());
  service.Shutdown();
  EXPECT_FALSE(service.RefreshTabsOnActivation());
}

}  // namespace ahoi::sync
