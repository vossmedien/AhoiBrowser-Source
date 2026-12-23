// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#include <algorithm>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/browser_setting_consent.h"
#include "ahoi/browser/sync/device_tabs_service.h"
#include "ahoi/browser/sync/history_sync_filter.h"
#include "ahoi/browser/sync/hybrid_logical_clock.h"
#include "ahoi/browser/sync/remote_command_security.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_payload_cryptor.h"
#include "ahoi/browser/sync/sync_provider.h"
#include "ahoi/browser/sync/sync_pump.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/browser/sync/sync_store.h"
#include "ahoi/browser/sync/sync_unittest_support.h"
#include "ahoi/browser/sync/tab_tree_sync_adapter.h"
#include "base/base64.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/boringssl/src/include/openssl/curve25519.h"

namespace ahoi::sync {
namespace {

using test_support::At;
using test_support::Id;
using test_support::kDeviceA;
using test_support::kDeviceB;
using test_support::SharedPageFor;
using test_support::Tab;
using test_support::Ts;
using test_support::Version;

// A live local Presence is admitted only next to its matching shared Page,
// and DeviceTabsService publishes a Presence only with that Page present.
TreeNodeRecord SharedPageOf(const RemoteTabRecord& tab) {
  return TreeNodeRecord{.id = *tab.tree_node_id,
                        .workspace_id =
                            Id("10000000-0000-4000-8000-0000000000f0"),
                        .kind = TreeNodeKind::kPage,
                        .title = tab.title,
                        .url = tab.url,
                        .sort_key = "0",
                        .created_at = Ts(1),
                        .modified_at = Ts(1),
                        .version = Version(kDeviceA, 1),
                        .is_temporary = true,
                        .target_kind = tab.target_kind};
}

// Seeds the Page and acknowledges its upload so the test's own outbox
// expectations cover only the Presence under test.
void SeedSharedPage(SyncStore* store, const RemoteTabRecord& tab) {
  const std::string mutation = "page-" + tab.id.AsLowercaseString();
  ASSERT_EQ(store->PutLocalRecord(SharedPageOf(tab), mutation),
            SyncStore::Result::kOk);
  ASSERT_EQ(store->AcknowledgeOutbox({mutation}), SyncStore::Result::kOk);
}

class SnapshotObserver final : public DeviceTabsService::Observer {
 public:
  void OnDeviceTabsSnapshot(const DeviceTabsSnapshot& snapshot) override {
    last = snapshot;
    ++calls;
  }

  DeviceTabsSnapshot last;
  int calls = 0;
};

class FakeSyncProvider final : public SyncProvider {
 public:
  struct UploadResult {
    bool success = true;
    std::vector<std::string> acknowledged_ids;
    std::string error;
  };
  struct DownloadResult {
    bool success = true;
    ProviderBatch batch;
    std::string error;
  };

  void Upload(std::vector<SyncChange> changes,
              UploadCallback callback) override {
    uploads.push_back(std::move(changes));
    ASSERT_FALSE(upload_results.empty());
    UploadResult result = std::move(upload_results.front());
    upload_results.pop_front();
    std::move(callback).Run(result.success, std::move(result.acknowledged_ids),
                            std::move(result.error));
  }

  void Download(std::string change_token, DownloadCallback callback) override {
    download_tokens.push_back(std::move(change_token));
    ASSERT_FALSE(download_results.empty());
    DownloadResult result = std::move(download_results.front());
    download_results.pop_front();
    std::move(callback).Run(result.success, std::move(result.batch),
                            std::move(result.error));
  }

  SyncAuthorization GetTransportAuthorization() override { return transport; }
  SyncAuthorization GetDownloadAuthorization(const std::string&) override {
    return delivery;
  }
  void SetIncomingCallback(IncomingCallback callback) override {
    incoming = std::move(callback);
  }
  void ReadPendingChanges(std::string token,
                          SyncAuthorization authorization,
                          DownloadCallback callback) override {
    ++cached_reads;
    ASSERT_TRUE(authorization && authorization.Run());
    ASSERT_FALSE(cached_results.empty());
    auto result = std::move(cached_results.front());
    cached_results.pop_front();
    std::move(callback).Run(result.success, std::move(result.batch),
                            std::move(result.error));
  }
  bool AcknowledgeDownloaded(std::string token,
                             SyncAuthorization authorization) override {
    if (!authorization || !authorization.Run())
      return false;
    acknowledged.push_back(std::move(token));
    if (after_ack)
      after_ack.Run();
    return true;
  }

  // Authorized transport and delivery are the default (a missing delivery
  // authorization fails closed); tests that exercise revocation replace them.
  SyncAuthorization transport = base::BindRepeating([] { return true; });
  SyncAuthorization delivery = base::BindRepeating([] { return true; });
  IncomingCallback incoming;
  base::RepeatingClosure after_ack;
  std::deque<DownloadResult> cached_results;
  std::vector<std::string> acknowledged;
  int cached_reads = 0;

  std::deque<UploadResult> upload_results;
  std::deque<DownloadResult> download_results;
  std::vector<std::vector<SyncChange>> uploads;
  std::vector<std::string> download_tokens;
};

ProviderBatch CachedTabBatch() {
  auto tab =
      Tab("10000000-0000-4000-8000-000000000091",
          "10000000-0000-4000-8000-000000000092",
          "10000000-0000-4000-8000-000000000093", "https://incoming.test",
          Version("10000000-0000-4000-8000-000000000092", 100));
  tab.opened_at = At(11644473600000010LL);
  tab.tree_node_id = Id("10000000-0000-4000-8000-000000000095");
  tab.target_kind = SharedTabTargetKind::kWeb;
  std::string payload;
  EXPECT_TRUE(SerializeRecord(tab, &payload));
  SyncChange change{.mutation_id = "cached-receive",
                    .entity_type = EntityType::kRemoteTab,
                    .entity_id = tab.id,
                    .version = tab.version,
                    .payload = std::move(payload)};
  return {{std::move(change)}, "incoming-token", false};
}

}  // namespace

TEST(HybridLogicalClockTest, TicksAndObservesWithStableDeviceTieBreak) {
  HybridLogicalClock clock("device-a");
  const HlcStamp first = clock.Tick(At(100));
  const HlcStamp second = clock.Tick(At(100));
  EXPECT_EQ(first.physical_time_us, 100);
  EXPECT_EQ(second.logical, 1u);
  EXPECT_GT(second, first);

  const HlcStamp observed = clock.Observe(
      HlcStamp{
          .physical_time_us = 200, .logical = 4, .device_tiebreak = "device-z"},
      At(150));
  EXPECT_EQ(observed.physical_time_us, 200);
  EXPECT_EQ(observed.logical, 5u);
  EXPECT_EQ(observed.device_tiebreak, "device-a");
}

TEST(SyncMergeTest, ConcurrentVersionsUseDeviceTieBreakAndAreIdempotent) {
  const SyncVersion left = Version(kDeviceA, 10);
  const SyncVersion right = Version(kDeviceB, 10);
  EXPECT_EQ(DecideMerge(left, "left", right, "right"),
            MergeDecision::kAcceptIncoming);
  EXPECT_EQ(DecideMerge(right, "right", left, "left"),
            MergeDecision::kKeepExisting);
  EXPECT_EQ(DecideMerge(left, "same", left, "same"), MergeDecision::kDuplicate);
  EXPECT_EQ(DecideMerge(left, "left", left, "different"),
            MergeDecision::kInvalid);
}

TEST(SyncSerializationTest, RemoteTabRoundTripsAndRejectsIncognitoEnvelope) {
  RemoteTabRecord tab =
      Tab("10000000-0000-4000-8000-000000000001",
          "10000000-0000-4000-8000-000000000002",
          "10000000-0000-4000-8000-000000000003", "https://example.test/path",
          Version(kDeviceA, 20));
  SyncRecord original = tab;
  std::string payload;
  ASSERT_TRUE(SerializeRecord(original, &payload));
  SyncRecord decoded;
  ASSERT_TRUE(DeserializeRecord(EntityType::kRemoteTab, payload, &decoded));
  EXPECT_EQ(std::get<RemoteTabRecord>(decoded).url, tab.url);
  EXPECT_EQ(std::get<RemoteTabRecord>(decoded).version, tab.version);

  tab.is_incognito = true;
  EXPECT_FALSE(ValidateRecord(tab));
  tab.is_incognito = false;
  tab.url = "https://user:password@example.test/private";
  EXPECT_FALSE(ValidateRecord(tab));
  tab.tombstone = true;
  tab.url = "file:///tmp/private";
  EXPECT_FALSE(ValidateRecord(tab));
}

// Wire v1 is removed (ADR 0009): the frozen Mac/iOS golden bytes fail closed.
TEST(SyncSerializationTest, RejectsLegacyMacIOSWireV1GoldenPayload) {
  constexpr char kLegacyPayload[] =
      "{\"device_id\":\"10000000-0000-4000-8000-000000000002\","
      "\"id\":\"10000000-0000-4000-8000-000000000001\","
      "\"is_incognito\":false,\"last_active\":\"11644473601000000\","
      "\"model_version\":1,\"opened_at\":\"11644473601000000\","
      "\"pinned\":false,"
      "\"session_id\":\"10000000-0000-4000-8000-000000000003\","
      "\"title\":\"Ahoi\",\"tombstone\":false,"
      "\"url\":\"https://example.test/path\","
      "\"version_device\":\"10000000-0000-4000-8000-000000000002\","
      "\"version_logical\":2,\"version_model\":1,"
      "\"version_physical\":\"11644473601000000\"}";
  SyncRecord decoded;
  EXPECT_FALSE(
      DeserializeRecord(EntityType::kRemoteTab, kLegacyPayload, &decoded));

  // Nor can a model-1 record be authored in the current format.
  RemoteTabRecord legacy =
      Tab("10000000-0000-4000-8000-000000000001",
          "10000000-0000-4000-8000-000000000002",
          "10000000-0000-4000-8000-000000000003", "https://example.test/path",
          Version(kDeviceA, 1000000, 2));
  legacy.model_version = 1;
  legacy.version.model_version = 1;
  std::string payload;
  EXPECT_FALSE(SerializeRecord(legacy, &payload));
}

TEST(SyncPayloadCryptorTest, AESGCMEnvelopeRoundTripsAndRejectsTampering) {
  Aes256GcmSyncPayloadCryptor cryptor(std::vector<uint8_t>(32, 0x42), 7);
  std::optional<std::string> sealed = cryptor.Seal("private payload");
  ASSERT_TRUE(sealed);
  EXPECT_EQ(sealed->find("private payload"), std::string::npos);
  EXPECT_EQ(cryptor.Open(*sealed), "private payload");
  (*sealed)[sealed->size() / 2] ^= 1;
  EXPECT_FALSE(cryptor.Open(*sealed));
}

TEST(SyncPayloadCryptorTest, OpensSharedCryptoKitGoldenEnvelope) {
  Aes256GcmSyncPayloadCryptor cryptor(std::vector<uint8_t>(32, 0), 1);
  constexpr char kEnvelope[] =
      R"({"algorithm":"AES-256-GCM","ciphertextAndTag":"zqdAPU1ga24HTsXTuvOdGNDRyKeZmWvwJluYtdSKuRk=","keyVersion":1,"nonce":"AAAAAAAAAAAAAAAA"})";
  EXPECT_EQ(cryptor.Open(kEnvelope), std::string(16, '\0'));
}

TEST(SyncMergeTest, TreeGraphRejectsCyclesAndCrossWorkspaceParents) {
  const base::Uuid workspace = Id("10000000-0000-4000-8000-000000000010");
  TreeNodeRecord folder_a{.id = Id("10000000-0000-4000-8000-000000000011"),
                          .workspace_id = workspace,
                          .kind = TreeNodeKind::kFolder,
                          .created_at = Ts(1),
                          .modified_at = Ts(1),
                          .version = Version(kDeviceA, 1)};
  TreeNodeRecord folder_b{.id = Id("10000000-0000-4000-8000-000000000012"),
                          .workspace_id = workspace,
                          .parent_id = folder_a.id,
                          .kind = TreeNodeKind::kFolder,
                          .created_at = Ts(2),
                          .modified_at = Ts(2),
                          .version = Version(kDeviceA, 2)};
  EXPECT_TRUE(ValidateTreeGraph({folder_a, folder_b}));
  folder_a.parent_id = folder_b.id;
  EXPECT_FALSE(ValidateTreeGraph({folder_a, folder_b}));
  folder_a.parent_id.reset();
  folder_b.workspace_id = Id("10000000-0000-4000-8000-000000000013");
  EXPECT_FALSE(ValidateTreeGraph({folder_a, folder_b}));
  folder_b.workspace_id = workspace;
  folder_a.tombstone = true;
  folder_b.parent_id = folder_a.id;
  EXPECT_TRUE(ValidateTreeGraph({folder_a, folder_b}));
}

TEST(SyncStoreTest, LocalMutationIsAtomicWithOutboxAndPersists) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  const base::FilePath path = temp_dir.GetPath().AppendASCII("sync.sqlite");
  const base::Uuid device = Id("10000000-0000-4000-8000-000000000020");
  const base::Uuid session = Id("10000000-0000-4000-8000-000000000021");
  const RemoteTabRecord tab = Tab(
      "10000000-0000-4000-8000-000000000022",
      device.AsLowercaseString().c_str(), session.AsLowercaseString().c_str(),
      "https://local.test", Version(kDeviceA, 30));

  {
    SyncStore store;
    ASSERT_TRUE(store.Initialize(path));
    ASSERT_NO_FATAL_FAILURE(SeedSharedPage(&store, tab));
    EXPECT_EQ(store.PutLocalRecord(tab, "mutation-local"),
              SyncStore::Result::kOk);
    EXPECT_EQ(store.PutLocalRecord(tab, "mutation-local"),
              SyncStore::Result::kAlreadyApplied);
    RemoteTabRecord conflicting = tab;
    conflicting.title = "different payload";
    EXPECT_EQ(store.PutLocalRecord(conflicting, "mutation-local"),
              SyncStore::Result::kConflict);
    EXPECT_EQ(store.PendingOutboxCount(), 1);
    std::vector<SyncChange> outbox;
    ASSERT_EQ(store.ReadOutbox(10, &outbox), SyncStore::Result::kOk);
    ASSERT_EQ(outbox.size(), 1u);
    EXPECT_EQ(outbox[0].mutation_id, "mutation-local");
    EXPECT_EQ(store.AcknowledgeOutbox({"mutation-local"}),
              SyncStore::Result::kOk);
    EXPECT_EQ(store.PendingOutboxCount(), 0);
  }
  {
    SyncStore store;
    ASSERT_TRUE(store.Initialize(path));
    std::vector<RemoteTabRecord> tabs;
    ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
    ASSERT_EQ(tabs.size(), 1u);
    EXPECT_EQ(tabs[0].url, "https://local.test");
  }
}

TEST(SyncStoreTest, CloudRecoveryPreservesRecordsAndRebuildsOutbox) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const RemoteTabRecord tab =
      Tab("10000000-0000-4000-8000-000000000023",
          "10000000-0000-4000-8000-000000000024",
          "10000000-0000-4000-8000-000000000025", "https://recovery.test",
          Version(kDeviceA, 35));
  ASSERT_NO_FATAL_FAILURE(SeedSharedPage(&store, tab));
  ASSERT_EQ(store.PutLocalRecord(tab, "before-account-change"),
            SyncStore::Result::kOk);
  EXPECT_EQ(store.PrepareOutboxForCloudRecovery(false), SyncStore::Result::kOk);
  EXPECT_EQ(store.PendingOutboxCount(), 0);
  SyncRecord retained;
  EXPECT_EQ(store.GetRecord(EntityType::kRemoteTab, tab.id, &retained),
            SyncStore::Result::kOk);
  EXPECT_EQ(store.PrepareOutboxForCloudRecovery(true), SyncStore::Result::kOk);
  std::vector<SyncChange> outbox;
  ASSERT_EQ(store.ReadOutbox(10, &outbox), SyncStore::Result::kOk);
  // Every retained record is republished: the Presence and its Page.
  ASSERT_EQ(outbox.size(), 2u);
  const auto presence =
      std::ranges::find(outbox, tab.id, &SyncChange::entity_id);
  ASSERT_NE(presence, outbox.end());
  std::string retained_payload;
  ASSERT_TRUE(SerializeRecord(retained, &retained_payload));
  EXPECT_NE(presence->mutation_id, "before-account-change");
  EXPECT_EQ(presence->payload, retained_payload);
}

TEST(SyncStoreTest, RemotePageIsIdempotentAndAdvancesTokenAtomically) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const RemoteTabRecord tab =
      Tab("10000000-0000-4000-8000-000000000030",
          "10000000-0000-4000-8000-000000000031",
          "10000000-0000-4000-8000-000000000032", "https://remote.test",
          Version(kDeviceB, 40));
  std::string payload;
  ASSERT_TRUE(SerializeRecord(tab, &payload));
  const SyncChange change{.mutation_id = "remote-mutation",
                          .entity_type = EntityType::kRemoteTab,
                          .entity_id = tab.id,
                          .kind = ChangeKind::kUpsert,
                          .version = tab.version,
                          .payload = payload};
  const ProviderBatch batch{
      .changes = {change}, .next_change_token = "token-1", .has_more = false};
  EXPECT_EQ(store.ApplyRemoteBatch(batch), SyncStore::Result::kOk);
  EXPECT_EQ(store.ApplyRemoteBatch(batch), SyncStore::Result::kOk);
  EXPECT_EQ(store.InboxCount(), 1);
  EXPECT_EQ(store.GetChangeToken(), "token-1");
  std::vector<RemoteTabRecord> tabs;
  ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
  ASSERT_EQ(tabs.size(), 1u);
  EXPECT_EQ(tabs[0].device_id, tab.device_id);

  RemoteTabRecord deleted = tab;
  deleted.tombstone = true;
  deleted.version = Version(kDeviceB, 41);
  ASSERT_TRUE(SerializeRecord(deleted, &payload));
  const SyncChange delete_change{.mutation_id = "remote-delete",
                                 .entity_type = EntityType::kRemoteTab,
                                 .entity_id = deleted.id,
                                 .kind = ChangeKind::kDelete,
                                 .version = deleted.version,
                                 .payload = payload};
  EXPECT_EQ(
      store.ApplyRemoteBatch(ProviderBatch{{delete_change}, "token-2", false}),
      SyncStore::Result::kOk);
  ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
  ASSERT_EQ(tabs.size(), 1u);
  EXPECT_TRUE(tabs[0].tombstone);
}

TEST(DeviceTabsServiceTest, PublishesNormalLocalAndRemoteTabsOnly) {
  auto store = std::make_unique<SyncStore>();
  ASSERT_TRUE(store->InitializeInMemory());
  const base::Uuid local_device = Id("10000000-0000-4000-8000-000000000040");
  auto service =
      DeviceTabsService::CreateForTesting(std::move(store), local_device);
  SnapshotObserver observer;
  service->Subscribe(&observer);
  EXPECT_EQ(observer.calls, 1);

  const RemoteTabRecord local =
      Tab("10000000-0000-4000-8000-000000000041",
          "10000000-0000-4000-8000-000000000040",
          "10000000-0000-4000-8000-000000000042", "https://local.test",
          Version(kDeviceA, 50));
  const RemoteTabRecord remote =
      Tab("10000000-0000-4000-8000-000000000043",
          "10000000-0000-4000-8000-000000000044",
          "10000000-0000-4000-8000-000000000045", "https://remote.test",
          Version(kDeviceB, 51));
  const DeviceSessionRecord local_session{.id = local.session_id,
                                          .device_id = local.device_id,
                                          .started_at = base::Time::Now(),
                                          .last_seen = base::Time::Now(),
                                          .version = Version(kDeviceA, 49)};
  const DeviceRecord remote_device{.id = remote.device_id,
                                   .type = DeviceType::kIPhone,
                                   .display_name = "iPhone",
                                   .created_at = Ts(1),
                                   .last_seen = Ts(52),
                                   .version = Version(kDeviceB, 52)};
  const WorkspaceRecord remote_workspace{
      .id = Id("10000000-0000-4000-8000-000000000047"),
      .name = "Mobil",
      .sort_key = "a",
      .created_at = Ts(1),
      .modified_at = Ts(53),
      .version = Version(kDeviceB, 53)};
  const DeviceSessionRecord remote_session{
      .id = remote.session_id,
      .device_id = remote.device_id,
      .started_at = base::Time::Now() - base::Days(8),
      .last_seen = base::Time::Now() - base::Days(8),
      .version = Version(kDeviceB, 54)};
  RemoteTabRecord incognito = remote;
  incognito.id = Id("10000000-0000-4000-8000-000000000046");
  incognito.is_incognito = true;
  ASSERT_NO_FATAL_FAILURE(SeedSharedPage(service->store_for_testing(), local));
  ASSERT_NO_FATAL_FAILURE(
      SeedSharedPage(service->store_for_testing(), remote));
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(local),
            SyncStore::Result::kOk);
  EXPECT_TRUE(observer.last.local_tabs.empty());
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(local_session),
            SyncStore::Result::kOk);
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(remote_device),
            SyncStore::Result::kOk);
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(remote_workspace),
            SyncStore::Result::kOk);
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(remote_session),
            SyncStore::Result::kOk);
  std::string payload;
  ASSERT_TRUE(SerializeRecord(remote, &payload));
  EXPECT_EQ(service->store_for_testing()->ApplyRemoteBatch(ProviderBatch{
                {SyncChange{"remote", EntityType::kRemoteTab, remote.id,
                            ChangeKind::kUpsert, remote.version, payload}},
                "token",
                false}),
            SyncStore::Result::kOk);
  EXPECT_EQ(observer.last.local_tabs.size(), 1u);
  EXPECT_TRUE(observer.last.remote_tabs.empty());
  // The offline device still lists its page as open.
  EXPECT_EQ(observer.last.remote_open_page_ids,
            std::vector<base::Uuid>{*remote.tree_node_id});

  // A Session's device_id is immutable, so the mismatch is a remote Presence
  // that claims the remote device but names the active local Session.
  RemoteTabRecord mismatched_session =
      Tab("10000000-0000-4000-8000-000000000048",
          "10000000-0000-4000-8000-000000000044",
          "10000000-0000-4000-8000-000000000042", "https://mismatch.test",
          Version(kDeviceB, 55));
  ASSERT_NO_FATAL_FAILURE(
      SeedSharedPage(service->store_for_testing(), mismatched_session));
  ASSERT_TRUE(SerializeRecord(mismatched_session, &payload));
  EXPECT_EQ(service->store_for_testing()->ApplyRemoteBatch(ProviderBatch{
                {SyncChange{"mismatch", EntityType::kRemoteTab,
                            mismatched_session.id, ChangeKind::kUpsert,
                            mismatched_session.version, payload}},
                "token-mismatch",
                false}),
            SyncStore::Result::kOk);
  EXPECT_EQ(observer.last.local_tabs.size(), 1u);
  EXPECT_TRUE(observer.last.remote_tabs.empty());

  DeviceSessionRecord current_session = remote_session;
  current_session.last_seen = base::Time::Now();
  current_session.version = Version(kDeviceB, 56);
  EXPECT_TRUE(DeviceTabsService::IsRemoteSessionActionable(current_session,
                                                           base::Time::Now()));
  current_session.last_seen = base::Time::Now() - base::Minutes(16);
  EXPECT_FALSE(DeviceTabsService::IsRemoteSessionActionable(current_session,
                                                            base::Time::Now()));
  current_session.last_seen = base::Time::Now();
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(current_session),
            SyncStore::Result::kOk);
  ASSERT_EQ(observer.last.remote_tabs.size(), 1u);
  EXPECT_EQ(observer.last.local_tabs[0].device_id, local_device);
  EXPECT_EQ(observer.last.remote_tabs[0].device_id, remote.device_id);
  ASSERT_EQ(observer.last.devices.size(), 1u);
  EXPECT_EQ(observer.last.devices[0].display_name, "iPhone");
  ASSERT_EQ(observer.last.workspaces.size(), 1u);
  EXPECT_EQ(observer.last.workspaces[0].name, "Mobil");
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(incognito),
            SyncStore::Result::kInvalidArgument);

  DeviceSessionRecord ended_session = current_session;
  ended_session.active = false;
  ended_session.version = Version(kDeviceB, 57);
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(ended_session),
            SyncStore::Result::kOk);
  EXPECT_TRUE(observer.last.remote_tabs.empty());
  EXPECT_TRUE(std::ranges::contains(observer.last.remote_open_page_ids,
                                    *remote.tree_node_id));
  // Closing its window ends the row while the shared page stays.
  RemoteTabRecord closed = remote;
  closed.tombstone = true;
  closed.version = Version(kDeviceB, 58);
  EXPECT_EQ(service->store_for_testing()->PutLocalRecord(closed),
            SyncStore::Result::kOk);
  EXPECT_FALSE(std::ranges::contains(observer.last.remote_open_page_ids,
                                     *remote.tree_node_id));
  service->Unsubscribe(&observer);
}

TEST(SyncPumpTest, AcknowledgesOutboxAndDrainsEveryRemotePage) {
  base::test::TaskEnvironment task_environment;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const RemoteTabRecord local =
      Tab("10000000-0000-4000-8000-000000000071",
          "10000000-0000-4000-8000-000000000072",
          "10000000-0000-4000-8000-000000000073", "https://local.test",
          Version(kDeviceA, 70));
  ASSERT_NO_FATAL_FAILURE(SeedSharedPage(&store, local));
  ASSERT_EQ(store.PutLocalRecord(local, "local-70"), SyncStore::Result::kOk);

  const RemoteTabRecord remote =
      Tab("10000000-0000-4000-8000-000000000074",
          "10000000-0000-4000-8000-000000000075",
          "10000000-0000-4000-8000-000000000076", "https://remote.test",
          Version(kDeviceB, 71));
  std::string payload;
  ASSERT_TRUE(SerializeRecord(remote, &payload));
  const SyncChange remote_change{.mutation_id = "remote-71",
                                 .entity_type = EntityType::kRemoteTab,
                                 .entity_id = remote.id,
                                 .kind = ChangeKind::kUpsert,
                                 .version = remote.version,
                                 .payload = payload};

  FakeSyncProvider provider;
  provider.upload_results.push_back(
      {.success = true, .acknowledged_ids = {"local-70"}});
  provider.download_results.push_back(
      {.success = true,
       .batch = ProviderBatch{{remote_change}, "page-1", true}});
  provider.download_results.push_back(
      {.success = true, .batch = ProviderBatch{{}, "page-2", false}});

  bool completed = false;
  SyncPump pump(&store, &provider);
  ASSERT_TRUE(pump.SyncNow(base::BindOnce(
      [](bool* completed, bool success, std::string error) {
        EXPECT_TRUE(success);
        EXPECT_TRUE(error.empty());
        *completed = true;
      },
      &completed)));
  task_environment.RunUntilIdle();

  EXPECT_TRUE(completed);
  EXPECT_FALSE(pump.syncing_for_testing());
  EXPECT_EQ(store.PendingOutboxCount(), 0);
  EXPECT_EQ(store.GetChangeToken(), "page-2");
  ASSERT_EQ(provider.uploads.size(), 1u);
  ASSERT_EQ(provider.uploads[0].size(), 1u);
  EXPECT_EQ(provider.download_tokens, (std::vector<std::string>{"", "page-1"}));
  std::vector<RemoteTabRecord> tabs;
  ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
  ASSERT_EQ(tabs.size(), 2u);
}

TEST(SyncPumpTest, InvalidAcknowledgementKeepsOutboxAndPersistsSafeBackoff) {
  base::test::TaskEnvironment task_environment;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  const RemoteTabRecord local =
      Tab("10000000-0000-4000-8000-000000000081",
          "10000000-0000-4000-8000-000000000082",
          "10000000-0000-4000-8000-000000000083", "https://local.test",
          Version(kDeviceA, 80));
  ASSERT_NO_FATAL_FAILURE(SeedSharedPage(&store, local));
  ASSERT_EQ(store.PutLocalRecord(local, "local-80"), SyncStore::Result::kOk);

  FakeSyncProvider provider;
  provider.upload_results.push_back(
      {.success = true, .acknowledged_ids = {"not-ours"}});
  bool completed = false;
  SyncPump pump(&store, &provider);
  ASSERT_TRUE(pump.SyncNow(base::BindOnce(
      [](bool* completed, bool success, std::string error) {
        EXPECT_FALSE(success);
        EXPECT_EQ(error, "provider_error");
        *completed = true;
      },
      &completed)));
  task_environment.RunUntilIdle();

  EXPECT_TRUE(completed);
  EXPECT_EQ(store.PendingOutboxCount(), 1);
  EXPECT_EQ(store.GetRetryState().attempt, 1);
  EXPECT_EQ(store.GetRetryState().last_error, "provider_error");
  EXPECT_TRUE(provider.download_tokens.empty());
}

TEST(SyncPumpTest, RejectsNonAdvancingProviderPaginationToken) {
  base::test::TaskEnvironment task_environment;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  FakeSyncProvider provider;
  provider.download_results.push_back(
      {.success = true, .batch = ProviderBatch{{}, "", true}});
  bool completed = false;
  SyncPump pump(&store, &provider);
  ASSERT_TRUE(pump.SyncNow(base::BindOnce(
      [](bool* completed, bool success, std::string error) {
        EXPECT_FALSE(success);
        EXPECT_EQ(error, "provider_error");
        *completed = true;
      },
      &completed)));
  task_environment.RunUntilIdle();

  EXPECT_TRUE(completed);
  EXPECT_EQ(store.GetRetryState().attempt, 1);
  ASSERT_EQ(provider.download_tokens.size(), 1u);
}

TEST(SyncReceiveBoundaryTest, CachedBurstPreservesOutgoingRetryAndFetchClaim) {
  base::test::TaskEnvironment tasks;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  ASSERT_EQ(store.MarkRetry(base::Time::Now() + base::Hours(1), "network"),
            SyncStore::Result::kOk);
  const auto retry = store.GetRetryState();
  FakeSyncProvider provider;
  provider.transport = provider.delivery =
      base::BindRepeating([] { return true; });
  provider.cached_results.push_back({.batch = CachedTabBatch()});
  provider.cached_results.push_back({.batch = {{}, "incoming-token", false}});
  SyncPump pump(&store, &provider);
  int updates = 0;
  pump.SetIncomingAppliedCallback(
      base::BindLambdaForTesting([&](SyncAuthorization scope) {
        EXPECT_TRUE(scope.Run());
        ++updates;
      }));
  for (int i = 0; i < 20; ++i)
    provider.incoming.Run(provider.transport);
  tasks.RunUntilIdle();
  EXPECT_EQ(provider.cached_reads, 2);
  EXPECT_EQ(updates, 1);
  EXPECT_TRUE(provider.uploads.empty());
  EXPECT_TRUE(provider.download_tokens.empty());
  EXPECT_EQ(store.GetRetryState(), retry);
  EXPECT_FALSE(store.HasCompletedInitialFetch());
  EXPECT_EQ(store.GetChangeToken(), "incoming-token");
  EXPECT_EQ(store.PendingOutboxCount(), 0);
  std::vector<RemoteTabRecord> tabs;
  ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
  ASSERT_EQ(tabs.size(), 1u);
  EXPECT_EQ(tabs.front().url, "https://incoming.test");
}

TEST(SyncReceiveBoundaryTest, OriginalDeliveryLeaseStaysRevokedAfterOffOn) {
  base::test::TaskEnvironment tasks;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  BrowserSettingConsent consent;
  const auto id = Id("10000000-0000-4000-8000-000000000094");
  consent.SetAllowed({id});
  FakeSyncProvider provider;
  provider.transport = base::BindRepeating([] { return true; });
  provider.delivery = consent.Capture(id);
  provider.cached_results.push_back({.batch = CachedTabBatch()});
  SyncPump pump(&store, &provider);
  int updates = 0;
  pump.SetIncomingAppliedCallback(
      base::BindLambdaForTesting([&](SyncAuthorization) { ++updates; }));
  provider.incoming.Run(provider.transport);
  consent.SetAllowed({});
  consent.SetAllowed({id});
  ASSERT_TRUE(consent.Capture(id).Run());
  tasks.RunUntilIdle();
  EXPECT_FALSE(provider.delivery.Run());
  EXPECT_TRUE(store.GetChangeToken().empty());
  EXPECT_TRUE(provider.acknowledged.empty());
  EXPECT_EQ(updates, 0);
}

TEST(SyncReceiveBoundaryTest, RevocationAtCommitRollsBackReceiveTransaction) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  BrowserSettingConsent consent;
  const auto id = Id("10000000-0000-4000-8000-000000000094");
  consent.SetAllowed({id});
  auto original = consent.Capture(id);
  int checks = 0;
  auto authority = base::BindLambdaForTesting([&] {
    if (++checks == 2) {
      consent.SetAllowed({});
      consent.SetAllowed({id});
    }
    return original.Run();
  });
  EXPECT_EQ(store.ApplyRemoteBatch(CachedTabBatch(), authority, true),
            SyncStore::Result::kNotAuthorized);
  EXPECT_EQ(checks, 2);
  EXPECT_TRUE(store.GetChangeToken().empty());
  EXPECT_FALSE(store.HasCompletedInitialFetch());
  std::vector<RemoteTabRecord> tabs;
  ASSERT_EQ(store.GetRemoteTabs(&tabs), SyncStore::Result::kOk);
  EXPECT_TRUE(tabs.empty());
}

TEST(SyncReceiveBoundaryTest, RevocationAfterAckCannotPublishUiState) {
  base::test::TaskEnvironment tasks;
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  BrowserSettingConsent consent;
  const auto id = Id("10000000-0000-4000-8000-000000000094");
  consent.SetAllowed({id});
  FakeSyncProvider provider;
  provider.transport = base::BindRepeating([] { return true; });
  provider.delivery = consent.Capture(id);
  provider.cached_results.push_back({.batch = CachedTabBatch()});
  provider.after_ack = base::BindLambdaForTesting([&] {
    consent.SetAllowed({});
    consent.SetAllowed({id});
  });
  SyncPump pump(&store, &provider);
  int updates = 0;
  pump.SetIncomingAppliedCallback(
      base::BindLambdaForTesting([&](SyncAuthorization) { ++updates; }));
  provider.incoming.Run(provider.transport);
  tasks.RunUntilIdle();
  EXPECT_EQ(provider.acknowledged.size(), 1u);
  EXPECT_EQ(store.GetChangeToken(), "incoming-token");
  EXPECT_FALSE(provider.delivery.Run());
  EXPECT_EQ(updates, 0);
}

}  // namespace ahoi::sync
