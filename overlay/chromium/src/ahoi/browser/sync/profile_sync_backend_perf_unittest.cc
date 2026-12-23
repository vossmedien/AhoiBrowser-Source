// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/profile_sync_backend.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_model.h"
#include "ahoi/browser/sync/sync_provider.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/browser/sync/sync_store.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/stringprintf.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/test/base/testing_profile.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/url_row.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

base::Uuid Id(unsigned value) {
  return base::Uuid::ParseLowercase(
      base::StringPrintf("d2000000-0000-4000-8000-%012x", value));
}

SyncAuthorization Approved() {
  return base::BindRepeating([] { return true; });
}

class ReadyTestProvider final : public SyncProvider {
 public:
  void Upload(std::vector<SyncChange>, UploadCallback callback) override {
    std::move(callback).Run(false, {}, "cancelled");
  }
  void Download(std::string, DownloadCallback callback) override {
    std::move(callback).Run(false, {}, "cancelled");
  }
  SyncAuthorization GetTransportAuthorization() override { return Approved(); }
  bool SendBeforeExit(const SyncChange& change, base::TimeDelta) override {
    if (sent_before_exit) {
      sent_before_exit->push_back(change);
    }
    return true;
  }

  raw_ptr<std::vector<SyncChange>> sent_before_exit = nullptr;
};

class CountingStoreObserver final : public SyncStoreObserver {
 public:
  void OnSyncStoreChanged() override { ++notifications; }
  int notifications = 0;
};

class CountingServiceObserver final : public ProfileSyncService::Observer {
 public:
  void OnAhoiDeviceTabsChanged(const DeviceTabsSnapshot&) override {
    ++device_tabs_notifications;
  }
  void OnAhoiSyncStatusChanged(const SyncTransportStatus&) override {
    ++status_notifications;
  }
  void Reset() {
    device_tabs_notifications = 0;
    status_notifications = 0;
  }

  int device_tabs_notifications = 0;
  int status_notifications = 0;
};

}  // namespace

class ProfileSyncBackendPerfTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(directory_.CreateUniqueTempDir());
    backend_ = std::make_unique<ProfileSyncBackend>(
        directory_.GetPath().AppendASCII("perf.sqlite"), Id(1), Id(2),
        "Perf Mac", /*transport_enabled=*/false, /*history_retention_days=*/90,
        /*bookmark_sync_enabled=*/false,
        base::BindRepeating(
            [](std::shared_ptr<std::atomic<bool>> cancelled) {
              return !cancelled->load();
            },
            profile_cancelled_));
    ASSERT_TRUE(backend_->Initialize().has_value());
  }

  void TearDown() override {
    backend_.reset();
    task_environment_.RunUntilIdle();
  }

  void EnableSharedTabWriteAuthority() {
    backend_->transport_enabled_ = true;
    backend_->provider_ = std::make_unique<ReadyTestProvider>();
    // Complete initial fetch and acknowledge device + capability rows so
    // SharedTabState().write_allowed becomes true.
    ASSERT_EQ(SyncStore::Result::kOk,
              backend_->store_->ApplyRemoteBatch(
                  {.next_change_token = "init-tok", .has_more = false},
                  Approved()));
    ASSERT_TRUE(
        backend_
            ->SetSharedTabNativeSupport({.projection = true, .capture = true})
            .has_value());
    std::vector<SyncChange> outbox;
    ASSERT_EQ(SyncStore::Result::kOk, backend_->store_->ReadOutbox(50, &outbox));
    std::vector<std::string> ack_ids;
    for (const SyncChange& change : outbox) {
      ack_ids.push_back(change.mutation_id);
    }
    ASSERT_FALSE(ack_ids.empty());
    ASSERT_EQ(SyncStore::Result::kOk,
              backend_->store_->AcknowledgeOutbox(ack_ids));
    ASSERT_TRUE(backend_->SharedTabState().write_allowed);
  }

  SyncStore& store() { return *backend_->store_; }
  ProfileSyncBackend& backend() { return *backend_; }
  void ReplaceProvider(std::unique_ptr<SyncProvider> provider) {
    backend_->provider_ = std::move(provider);
  }
  HlcStamp TickClock(base::Time now) { return backend_->clock_.Tick(now); }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir directory_;
  std::shared_ptr<std::atomic<bool>> profile_cancelled_ =
      std::make_shared<std::atomic<bool>>(false);
  std::unique_ptr<ProfileSyncBackend> backend_;
};

TEST_F(ProfileSyncBackendPerfTest,
       ApplySharedTabCaptureEmptyGuardSkipsStoreWriteAndSnapshotEcho) {
  EnableSharedTabWriteAuthority();

  const base::Time now = base::Time::Now();
  WorkspaceRecord ws{.id = Id(10),
                     .name = "Main",
                     .sort_key = "0",
                     .created_at = now,
                     .modified_at = now,
                     .version = {.stamp = TickClock(now)}};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(ws));
  TreeNodeRecord page{.id = Id(20),
                      .workspace_id = ws.id,
                      .kind = TreeNodeKind::kPage,
                      .title = "Docs",
                      .url = "https://docs.example/",
                      .sort_key = "0",
                      .created_at = now,
                      .modified_at = now,
                      .version = {.stamp = TickClock(now)},
                      .is_temporary = false,
                      .target_kind = SharedTabTargetKind::kWeb};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(page));
  auto make_request = [&](uint64_t generation) {
    SharedTabCaptureRequest request;
    request.capture.generation = generation;
    request.capture.status = LocalTabCaptureStatus::kComplete;
    request.capture.tabs.push_back({.stable_key = "win-1:tab-1",
                                    .sync_id = Id(30),
                                    .workspace_id = ws.id,
                                    .url = page.url,
                                    .title = page.title,
                                    .pinned = true,
                                    .active = true,
                                    .tree_node_id = page.id,
                                    .target_kind = SharedTabTargetKind::kWeb});
    request.window_keys["win-1"] = {"win-1:tab-1"};
    request.authorization = Approved();
    return request;
  };

  CountingStoreObserver observer;
  store().AddObserver(&observer);

  // Generation 1 writes the initial presence row.
  backend().BeginSharedTabCapture(1);
  const SharedTabCaptureResult first =
      backend().ApplySharedTabCapture(make_request(1));
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied, first.disposition);
  EXPECT_TRUE(first.needs_sync);
  EXPECT_TRUE(first.snapshot.has_value());
  EXPECT_EQ(1, observer.notifications);
  const int64_t outbox_after_first = store().PendingOutboxCount();

  // Generation 2 with identical presence (within 5s active window): empty-guard
  // must skip PutLocalBatch(), leave SyncStore untouched, and omit snapshot echo.
  backend().BeginSharedTabCapture(2);
  const SharedTabCaptureResult second =
      backend().ApplySharedTabCapture(make_request(2));
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied, second.disposition);
  EXPECT_FALSE(second.needs_sync);
  EXPECT_FALSE(second.snapshot.has_value());
  EXPECT_EQ(1, observer.notifications);
  EXPECT_EQ(outbox_after_first, store().PendingOutboxCount());

  // A fast switch away and back must survive the store round-trip even
  // when no other metadata or five-second activity bucket changed.
  for (uint64_t generation : {3u, 4u}) {
    auto request = make_request(generation);
    const bool selected = generation == 4;
    request.capture.tabs.front().active = selected;
    backend().BeginSharedTabCapture(generation);
    auto result = backend().ApplySharedTabCapture(std::move(request));
    EXPECT_TRUE(result.needs_sync);
    SyncRecord stored;
    ASSERT_EQ(SyncStore::Result::kOk,
              store().GetRecord(EntityType::kRemoteTab, Id(30), &stored));
    EXPECT_EQ(selected, std::get<RemoteTabRecord>(stored).selected_in_window);
  }

  store().RemoveObserver(&observer);
}

TEST_F(ProfileSyncBackendPerfTest,
       ClosedWindowEndsItsRowsAndKeepsPagesAndOtherWindows) {
  EnableSharedTabWriteAuthority();

  const base::Time now = base::Time::Now();
  WorkspaceRecord workspace{.id = Id(40),
                             .name = "Main",
                             .sort_key = "0",
                             .created_at = now,
                             .modified_at = now,
                             .version = {.stamp = TickClock(now)}};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(workspace));
  TreeNodeRecord page{.id = Id(41),
                      .workspace_id = workspace.id,
                      .kind = TreeNodeKind::kPage,
                      .title = "Detached",
                      .url = "https://detached.example/",
                      .sort_key = "0",
                      .created_at = now,
                      .modified_at = now,
                      .version = {.stamp = TickClock(now)},
                      .target_kind = SharedTabTargetKind::kWeb};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(page));
  TreeNodeRecord still_live_page{
      .id = Id(43),
      .workspace_id = workspace.id,
      .kind = TreeNodeKind::kPage,
      .title = "Still live",
      .url = "https://live.example/",
      .sort_key = "1",
      .created_at = now,
      .modified_at = now,
      .version = {.stamp = TickClock(now)},
      .target_kind = SharedTabTargetKind::kWeb};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(still_live_page));

  SharedTabCaptureRequest request;
  request.capture.generation = 1;
  request.capture.status = LocalTabCaptureStatus::kComplete;
  request.capture.tabs.push_back({.stable_key = "detached:tab",
                                  .sync_id = Id(42),
                                  .workspace_id = workspace.id,
                                  .url = page.url,
                                  .title = page.title,
                                  .pinned = true,
                                  .active = true,
                                  .tree_node_id = page.id,
                                  .target_kind = SharedTabTargetKind::kWeb});
  request.capture.tabs.push_back({.stable_key = "live:tab",
                                  .sync_id = Id(44),
                                  .workspace_id = workspace.id,
                                  .url = still_live_page.url,
                                  .title = still_live_page.title,
                                  .pinned = true,
                                  .active = true,
                                  .tree_node_id = still_live_page.id,
                                  .target_kind = SharedTabTargetKind::kWeb});
  request.window_keys["detached"] = {"detached:tab"};
  request.window_keys["live"] = {"live:tab"};
  request.authorization = Approved();
  backend().BeginSharedTabCapture(1);
  ASSERT_EQ(SharedTabCaptureDisposition::kApplied,
            backend().ApplySharedTabCapture(std::move(request)).disposition);

  const SharedTabCaptureResult closed =
      backend().CloseDetachedWindow("detached");
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied, closed.disposition);
  EXPECT_TRUE(closed.needs_sync);
  SyncRecord stored;
  ASSERT_EQ(SyncStore::Result::kOk,
            store().GetRecord(EntityType::kRemoteTab, Id(42), &stored));
  EXPECT_TRUE(IsTombstone(stored));
  ASSERT_EQ(SyncStore::Result::kOk,
            store().GetRecord(EntityType::kTreeNode, page.id, &stored));
  EXPECT_FALSE(IsTombstone(stored));
  ASSERT_EQ(SyncStore::Result::kOk,
            store().GetRecord(EntityType::kRemoteTab, Id(44), &stored));
  EXPECT_FALSE(IsTombstone(stored));
  EXPECT_TRUE(std::get<RemoteTabRecord>(stored).selected_in_window);
  // Closing it again finds nothing left and publishes nothing.
  EXPECT_FALSE(backend().CloseDetachedWindow("detached").needs_sync);
}

// Close a window, then open the same page in another one: the page keeps its
// tree node but gets a new presence row.
TEST_F(ProfileSyncBackendPerfTest, ReopenedPageReplacesItsDetachedPresence) {
  EnableSharedTabWriteAuthority();
  const base::Time now = base::Time::Now();
  const WorkspaceRecord workspace{.id = Id(50),
                                  .name = "Main",
                                  .sort_key = "0",
                                  .created_at = now,
                                  .modified_at = now,
                                  .version = {.stamp = TickClock(now)}};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(workspace));
  for (const unsigned page : {51u, 52u}) {
    ASSERT_EQ(SyncStore::Result::kOk,
              store().PutLocalRecord(
                  TreeNodeRecord{.id = Id(page),
                                 .workspace_id = workspace.id,
                                 .kind = TreeNodeKind::kPage,
                                 .title = "Page",
                                 .url = "https://page.example/",
                                 .sort_key = "0",
                                 .created_at = now,
                                 .modified_at = now,
                                 .version = {.stamp = TickClock(now)},
                                 .target_kind = SharedTabTargetKind::kWeb}));
  }
  const auto capture = [&](uint64_t generation, const std::string& window,
                           std::vector<std::pair<unsigned, unsigned>> tabs) {
    SharedTabCaptureRequest request;
    request.capture.generation = generation;
    request.capture.status = LocalTabCaptureStatus::kComplete;
    request.window_keys[window] = {};
    for (const auto& [presence, page] : tabs) {
      const std::string key = window + base::StringPrintf(":%u", presence);
      request.window_keys[window].insert(key);
      request.capture.tabs.push_back(
          {.stable_key = key,
           .sync_id = Id(presence),
           .workspace_id = workspace.id,
           .url = "https://page.example/",
           .title = "Page",
           .tree_node_id = Id(page),
           .target_kind = SharedTabTargetKind::kWeb});
    }
    request.authorization = Approved();
    backend().BeginSharedTabCapture(generation);
    return backend().ApplySharedTabCapture(std::move(request)).disposition;
  };
  const auto is_closed = [&](unsigned presence) {
    SyncRecord stored;
    EXPECT_EQ(SyncStore::Result::kOk,
              store().GetRecord(EntityType::kRemoteTab, Id(presence), &stored));
    return IsTombstone(stored);
  };
  ASSERT_EQ(SharedTabCaptureDisposition::kApplied,
            capture(1, "first", {{61, 51}, {62, 52}}));
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied,
            capture(2, "second", {{63, 51}}));
  EXPECT_TRUE(is_closed(61));
  EXPECT_FALSE(is_closed(63));
  // The other page of the closed window was not opened again.
  EXPECT_FALSE(is_closed(62));
  // Publishing goes on, also for later closes.
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied, capture(3, "second", {}));
  EXPECT_TRUE(is_closed(63));
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied,
            backend().CloseDetachedWindow("first").disposition);
  EXPECT_TRUE(is_closed(62));
  // A tab that was dragged out is reported by its new window only after the
  // old one is gone. It is the same tab with the same row, not an error.
  EXPECT_EQ(SharedTabCaptureDisposition::kApplied,
            capture(4, "third", {{62, 52}}));
  EXPECT_FALSE(is_closed(62));
}

TEST_F(ProfileSyncBackendPerfTest, QuittingEndsTheSessionAndSendsItOnce) {
  EnableSharedTabWriteAuthority();
  std::vector<SyncChange> sent;
  auto provider = std::make_unique<ReadyTestProvider>();
  provider->sent_before_exit = &sent;
  ReplaceProvider(std::move(provider));
  // The last window is gone, so no window can answer a capture any more.
  ASSERT_TRUE(backend().SetSharedTabNativeSupport({}).has_value());

  backend().EndSession(profile_cancelled_);
  EXPECT_TRUE(profile_cancelled_->load());
  ASSERT_EQ(1u, sent.size());
  SyncRecord ended;
  ASSERT_TRUE(ValidateChangeEnvelope(sent.front(), &ended));
  EXPECT_EQ(Id(2), std::get<DeviceSessionRecord>(ended).id);
  EXPECT_FALSE(std::get<DeviceSessionRecord>(ended).active);
  SyncRecord stored;
  ASSERT_EQ(SyncStore::Result::kOk,
            store().GetRecord(EntityType::kDeviceSession, Id(2), &stored));
  EXPECT_FALSE(std::get<DeviceSessionRecord>(stored).active);
  // The queued copy still reaches the server when this send was lost.
  EXPECT_GT(store().PendingOutboxCount(), 0);
}

TEST_F(ProfileSyncBackendPerfTest, RevokedProfileNeitherWritesNorSendsAnEnd) {
  std::vector<SyncChange> sent;
  auto provider = std::make_unique<ReadyTestProvider>();
  provider->sent_before_exit = &sent;
  ReplaceProvider(std::move(provider));
  profile_cancelled_->store(true);
  const int64_t outbox = store().PendingOutboxCount();
  backend().EndSession(profile_cancelled_);
  EXPECT_TRUE(sent.empty());
  EXPECT_EQ(outbox, store().PendingOutboxCount());
}

TEST_F(ProfileSyncBackendPerfTest, DecodedRecordsFollowEveryWrite) {
  const base::Time now = base::Time::Now();
  const auto names = [&] {
    std::vector<SyncRecord> records;
    EXPECT_EQ(SyncStore::Result::kOk,
              store().GetRecords(EntityType::kWorkspace, &records));
    std::vector<std::string> result;
    for (const auto& record : records) {
      result.push_back(std::get<WorkspaceRecord>(record).name);
    }
    return result;
  };
  WorkspaceRecord workspace{.id = Id(70),
                            .name = "Before",
                            .sort_key = "0",
                            .created_at = now,
                            .modified_at = now,
                            .version = {.stamp = TickClock(now)}};
  EXPECT_TRUE(names().empty());
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(workspace));
  EXPECT_EQ(std::vector<std::string>{"Before"}, names());

  // A batch that rolls back after its first row was written leaves no trace.
  workspace.name = "Rolled back";
  workspace.version = {.stamp = TickClock(now)};
  int calls = 0;
  EXPECT_EQ(SyncStore::Result::kNotAuthorized,
            store().PutLocalBatch(
                {workspace}, base::BindRepeating(
                                 [](int* calls) { return ++*calls == 1; },
                                 base::Unretained(&calls))));
  EXPECT_EQ(std::vector<std::string>{"Before"}, names());

  workspace.name = "After";
  workspace.version = {.stamp = TickClock(now)};
  ASSERT_EQ(SyncStore::Result::kOk, store().PutLocalRecord(workspace));
  EXPECT_EQ(std::vector<std::string>{"After"}, names());
}

TEST_F(ProfileSyncBackendPerfTest, IdlePollWakesNobody) {
  ASSERT_EQ(SyncStore::Result::kOk,
            store().ApplyRemoteBatch({.next_change_token = "t"}, Approved()));
  CountingStoreObserver observer;
  store().AddObserver(&observer);
  EXPECT_EQ(SyncStore::Result::kOk,
            store().ApplyRemoteBatch({.next_change_token = "t"}, Approved()));
  EXPECT_EQ(SyncStore::Result::kOk, store().ClearRetry());
  EXPECT_EQ(0, observer.notifications);
  store().RemoveObserver(&observer);
}

TEST_F(ProfileSyncBackendPerfTest,
       AddHistoryVisitWritesSingleRecordWithoutFullStateRoundtrip) {
  const base::Time now = base::Time::Now();
  const int64_t outbox_before = store().PendingOutboxCount();

  const std::optional<bool> written = backend().AddHistoryVisit(
      "https://example.test/page", "Example", now, "link", /*visit_id=*/42);
  ASSERT_TRUE(written.has_value());
  EXPECT_TRUE(*written);
  EXPECT_EQ(outbox_before + 1, store().PendingOutboxCount());
  EXPECT_TRUE(backend().HasLiveHistoryRecord("https://example.test/page"));

  // Oversized URL stays local-only and reports written=false without error.
  std::string too_long = "https://example.test/";
  too_long.append(16385 - too_long.size(), 'a');
  const std::optional<bool> skipped =
      backend().AddHistoryVisit(too_long, "Too long", now, "link", 43);
  ASSERT_TRUE(skipped.has_value());
  EXPECT_FALSE(*skipped);
  EXPECT_EQ(outbox_before + 1, store().PendingOutboxCount());
}

class ProfileSyncServiceHistoryDebounceTest : public testing::Test {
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

  void RecordVisit(ProfileSyncService* service,
                   const GURL& url,
                   int64_t visit_id) {
    history::URLRow row(url);
    row.set_title(u"Visited");
    row.set_hidden(false);
    history::VisitRow visit;
    visit.visit_id = visit_id;
    visit.visit_time = base::Time::Now();
    visit.transition = ui::PAGE_TRANSITION_LINK;
    visit.source = history::SOURCE_BROWSED;
    service->OnURLVisited(service->history_service_,
                          history::VisitedURLInfo(row, visit));
  }

  void DrainBackend(ProfileSyncService* service) {
    for (int i = 0; i < 4; ++i) {
      if (!service->backend_.is_null()) {
        service->backend_.FlushPostedTasksForTesting();
      }
      task_environment_.RunUntilIdle();
    }
  }

  bool HistorySyncTimerRunning(const ProfileSyncService& service) const {
    return service.history_sync_timer_.IsRunning();
  }

  content::BrowserTaskEnvironment task_environment_{
      content::BrowserTaskEnvironment::TimeSource::MOCK_TIME};
};

TEST_F(ProfileSyncServiceHistoryDebounceTest,
       OnURLVisitedDebouncesSyncWithoutImmediateStateRoundtrip) {
  auto profile = CreateProfile();
  profile->GetPrefs()->SetBoolean(kSyncEnabledPref, true);

  ProfileSyncService service(profile.get());
  DrainBackend(&service);
  ASSERT_TRUE(service.initialized());

  CountingServiceObserver observer;
  service.AddObserver(&observer);
  observer.Reset();

  const int pending_before = service.transport_status().pending_outbox;
  RecordVisit(&service, GURL("https://nav-one.example/"), 101);
  RecordVisit(&service, GURL("https://nav-two.example/"), 102);
  RecordVisit(&service, GURL("https://nav-three.example/"), 103);
  DrainBackend(&service);

  // Visits are written on the backend and coalesced behind history_sync_timer_
  // without an immediate full CurrentState() / OnBackendState() roundtrip.
  EXPECT_TRUE(HistorySyncTimerRunning(service));
  EXPECT_EQ(0, observer.device_tabs_notifications);
  EXPECT_EQ(0, observer.status_notifications);

  // After the 3s debounce window, one coalesced SyncNow() runs and updates
  // pending_outbox with all 3 visits in a single round.
  task_environment_.FastForwardBy(base::Seconds(3));
  DrainBackend(&service);
  EXPECT_FALSE(HistorySyncTimerRunning(service));
  EXPECT_EQ(pending_before + 3, service.transport_status().pending_outbox);
  EXPECT_EQ(1, observer.status_notifications);

  service.RemoveObserver(&observer);
  service.Shutdown();
}

}  // namespace ahoi::sync
