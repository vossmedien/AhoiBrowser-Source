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

  void PrepareCaptureTimer(ProfileSyncService& service) {
    service.publish_timer_.Stop();
    service.shared_tab_state_.write_allowed = true;
    service.registered_window_keys_.insert("window-1");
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

}  // namespace ahoi::sync
