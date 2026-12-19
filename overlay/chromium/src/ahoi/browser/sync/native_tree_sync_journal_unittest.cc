// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/native_tree_sync_journal.h"

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/device_tabs_service.h"
#include "ahoi/browser/sync/hybrid_logical_clock.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_store.h"
#include "ahoi/browser/sync/tab_tree_sync_adapter.h"
#include "ahoi/browser/themes/space_theme.h"
#include "base/functional/bind.h"
#include "base/strings/stringprintf.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

using Result = SyncStore::Result;

base::Uuid Id(unsigned value) {
  return base::Uuid::ParseLowercase(
      base::StringPrintf("b0000000-0000-4000-8000-%012x", value));
}

base::Time At() {
  return base::Time::UnixEpoch() + base::Seconds(1);
}

SyncVersion Version() {
  return {.stamp = {.physical_time_us = kMinimumSyncClockPhysicalUs + 1000000,
                    .device_tiebreak = Id(1).AsLowercaseString()}};
}

SyncAuthorization Approved() {
  return base::BindRepeating([] { return true; });
}

WorkspaceRecord Workspace(unsigned id) {
  return {.id = Id(id),
          .name = "Workspace",
          .sort_key = "0",
          .created_at = At(),
          .modified_at = At(),
          .version = Version()};
}

constexpr uint32_t kCoral = 0xFFE8735A;
constexpr uint32_t kViolet = 0xFF7A6AE6;
constexpr uint32_t kTeal = 0xFF1FA7AE;

}  // namespace

// One Workspace with an accent, shared and native alike. SetBaseline()
// records what the native side last observed.
class NativeTreeSyncJournalThemeTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(store_.InitializeInMemory());
    native_.tree.workspaces.push_back({.id = Id(2),
                                       .name = u"Workspace",
                                       .sort_key = "0",
                                       .accent_argb = kCoral,
                                       .created_at = At(),
                                       .modified_at = At()});
  }

  tab_tree::Workspace& workspace() { return native_.tree.workspaces.front(); }

  void Share() {
    ASSERT_EQ(Result::kOk, store_.PutLocalRecord(
                               WorkspaceToSyncRecord(workspace(), Version())));
  }

  // `theme_known` false is a baseline from before #40: the bare accent number,
  // with or without a theme.
  void SetBaseline(bool theme_known) {
    tab_tree::TabTreeSnapshot tree = native_.tree;
    if (!theme_known) {
      tree.workspaces.front().theme.reset();
    }
    const auto receipt = journal_.PlanProjection(tree, Approved());
    ASSERT_TRUE(receipt);
    native_.baseline_receipt = *receipt;
    if (!theme_known) {
      DCHECK_CALLED_ON_VALID_SEQUENCE(store_.sequence_checker_);
      sql::Statement strip(store_.db_.GetUniqueStatement(
          "UPDATE sync_native_tree_receipts SET payload=replace(payload,'{}',"
          "'') WHERE receipt_id=?"));
      strip.BindString(0, *receipt);
      ASSERT_TRUE(strip.Run());
    }
  }

  void Edit(std::optional<themes::SpaceTheme> theme) {
    workspace().theme = std::move(theme);
    workspace().modified_at += base::Seconds(1);
  }

  // An edit from another device that the native row has not applied yet.
  void RemoteEdit(uint32_t accent,
                  std::optional<themes::SpaceTheme> theme,
                  base::Time when = base::Time::Now()) {
    WorkspaceRecord remote = Shared();
    remote.accent_argb = accent;
    remote.theme = std::move(theme);
    remote.modified_at = when;
    remote_clock_.Observe(remote.version.stamp, when);
    remote.version = {.stamp = remote_clock_.Tick(when)};
    const SyncRecord existing = Shared();
    SyncRecord stamped = remote;
    ASSERT_TRUE(StampLocalMutation(&existing, &stamped));
    ASSERT_EQ(Result::kOk, store_.PutLocalRecord(stamped));
  }

  bool Reconcile() {
    bool wrote = false;
    EXPECT_TRUE(journal_.ReconcileLocal(native_, &clock_, Approved(),
                                        Approved(), &wrote));
    return wrote;
  }

  WorkspaceRecord Shared() {
    SyncRecord record;
    EXPECT_EQ(Result::kOk,
              store_.GetRecord(EntityType::kWorkspace, Id(2), &record));
    return std::get<WorkspaceRecord>(record);
  }

  SyncStore store_;
  HybridLogicalClock clock_{Id(1).AsLowercaseString()};
  HybridLogicalClock remote_clock_{Id(9).AsLowercaseString()};
  NativeTreeSyncJournal journal_{&store_};
  NativeTreeSyncSnapshot native_;
};

// A live shared folder in another Workspace has the same ID as a native
// folder (stable Arc-derived IDs). The folder is not overwritten, and its new
// native child must still sync, at the Workspace root, instead of one invalid
// parent rejecting the whole batch (#131).
TEST(NativeTreeSyncJournalTest, ChildOfFolderInAnotherWorkspaceStillSyncs) {
  SyncStore store;
  ASSERT_TRUE(store.InitializeInMemory());
  HybridLogicalClock clock(Id(1).AsLowercaseString());
  NativeTreeSyncJournal journal(&store);
  const WorkspaceRecord shared_workspace = Workspace(2);
  const WorkspaceRecord native_workspace = Workspace(5);
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(shared_workspace));
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(native_workspace));
  const TreeNodeRecord shared_folder{.id = Id(3),
                                     .workspace_id = shared_workspace.id,
                                     .kind = TreeNodeKind::kFolder,
                                     .title = "Shared folder",
                                     .sort_key = "0",
                                     .created_at = At(),
                                     .modified_at = At(),
                                     .version = Version()};
  ASSERT_EQ(Result::kOk, store.PutLocalRecord(shared_folder));

  NativeTreeSyncSnapshot native;
  native.tree.workspaces.push_back({.id = native_workspace.id,
                                    .name = u"Workspace",
                                    .sort_key = "0",
                                    .created_at = At(),
                                    .modified_at = At()});
  native.tree.nodes.push_back({.id = shared_folder.id,
                               .workspace_id = native_workspace.id,
                               .type = tab_tree::TreeNodeType::kFolder,
                               .title = u"Native folder",
                               .sort_key = "0",
                               .created_at = At(),
                               .modified_at = At()});
  native.tree.nodes.push_back({.id = Id(4),
                               .workspace_id = native_workspace.id,
                               .parent_id = shared_folder.id,
                               .type = tab_tree::TreeNodeType::kSavedPage,
                               .title = u"Child page",
                               .url = GURL("https://example.test/child"),
                               .sort_key = "0",
                               .created_at = At(),
                               .modified_at = At()});

  bool wrote = false;
  ASSERT_TRUE(
      journal.ReconcileLocal(native, &clock, Approved(), Approved(), &wrote));
  EXPECT_TRUE(wrote);

  SyncRecord child;
  ASSERT_EQ(Result::kOk, store.GetRecord(EntityType::kTreeNode, Id(4), &child));
  const auto& stored_child = std::get<TreeNodeRecord>(child);
  EXPECT_FALSE(stored_child.tombstone);
  EXPECT_FALSE(stored_child.parent_id);
  EXPECT_EQ(native_workspace.id, stored_child.workspace_id);
  EXPECT_EQ("https://example.test/child", stored_child.url);

  SyncRecord folder;
  ASSERT_EQ(Result::kOk,
            store.GetRecord(EntityType::kTreeNode, shared_folder.id, &folder));
  const auto& stored_folder = std::get<TreeNodeRecord>(folder);
  EXPECT_EQ("Shared folder", stored_folder.title);
  EXPECT_EQ(shared_workspace.id, stored_folder.workspace_id);
  EXPECT_FALSE(stored_folder.tombstone);
}

// #40: the accent stays the same in all these edits; each one must publish the
// accent group, and only that group and the edit time, exactly once.
TEST_F(NativeTreeSyncJournalThemeTest, ThemeEditsPublishWithoutAnAccentChange) {
  Share();
  SetBaseline(/*theme_known=*/true);
  for (const std::optional<themes::SpaceTheme>& theme :
       {std::optional(themes::SpaceTheme({kCoral, kViolet}, 0)),
        std::optional(themes::SpaceTheme({kCoral, kTeal}, 0)),
        std::optional(themes::SpaceTheme({kCoral, kTeal, kViolet}, 0)),
        std::optional(themes::SpaceTheme({kCoral, kTeal, kViolet}, 25)),
        std::optional<themes::SpaceTheme>()}) {
    const WorkspaceRecord before = Shared();
    Edit(theme);
    EXPECT_TRUE(Reconcile());
    const WorkspaceRecord after = Shared();
    EXPECT_EQ(kCoral, after.accent_argb);
    EXPECT_EQ(theme, after.theme);
    EXPECT_GT(after.field_versions.at("accent_argb"),
              before.field_versions.at("accent_argb"));
    EXPECT_EQ(before.field_versions.at("name"),
              after.field_versions.at("name"));
    EXPECT_FALSE(Reconcile());
    EXPECT_EQ(after.version.stamp, Shared().version.stamp);
  }
}

// The first reconcile after the update compares a themed Workspace with a
// baseline that holds its accent only.
TEST_F(NativeTreeSyncJournalThemeTest,
       OlderBaselineOfAnUnchangedThemeWritesNothing) {
  workspace().theme = themes::SpaceTheme({kCoral, kViolet}, 0);
  Share();
  SetBaseline(/*theme_known=*/false);
  EXPECT_FALSE(Reconcile());
  // From here on the baseline names the theme: removing it publishes.
  Edit(std::nullopt);
  EXPECT_TRUE(Reconcile());
  EXPECT_FALSE(Shared().theme);
}

TEST_F(NativeTreeSyncJournalThemeTest,
       OlderBaselineNeverReplacesANewerRemoteTheme) {
  const themes::SpaceTheme newer({kCoral, kTeal}, 10);
  workspace().theme = themes::SpaceTheme({kCoral, kViolet}, 0);
  Share();
  SetBaseline(/*theme_known=*/false);
  RemoteEdit(kCoral, newer);
  const HlcStamp stamp = Shared().field_versions.at("accent_argb");
  EXPECT_FALSE(Reconcile());
  EXPECT_EQ(newer, Shared().theme);

  // Not together with an unrelated edit of the still stale row either.
  SetBaseline(/*theme_known=*/false);
  workspace().name = u"Renamed";
  workspace().modified_at += base::Seconds(9);
  EXPECT_TRUE(Reconcile());
  EXPECT_EQ("Renamed", Shared().name);
  EXPECT_EQ(newer, Shared().theme);
  EXPECT_EQ(stamp, Shared().field_versions.at("accent_argb"));
}

TEST_F(NativeTreeSyncJournalThemeTest,
       OlderBaselineKeepsARemoteRemovalOfTheTheme) {
  workspace().theme = themes::SpaceTheme({kCoral, kViolet}, 0);
  Share();
  SetBaseline(/*theme_known=*/false);
  RemoteEdit(kCoral, std::nullopt);
  EXPECT_FALSE(Reconcile());
  EXPECT_FALSE(Shared().theme);

  // The removal, then a newer plain accent, also outlive an unrelated edit of
  // the stale row.
  for (const char16_t* name : {u"Renamed", u"Renamed again"}) {
    SetBaseline(/*theme_known=*/false);
    workspace().name = name;
    workspace().modified_at += base::Seconds(9);
    const WorkspaceRecord before = Shared();
    EXPECT_TRUE(Reconcile());
    EXPECT_NE(before.name, Shared().name);
    EXPECT_EQ(before.accent_argb, Shared().accent_argb);
    EXPECT_FALSE(Shared().theme);
    RemoteEdit(kTeal, std::nullopt);
  }
}

// From #40 on the baseline says that there was no theme, so a first theme over
// another device's plain accent is published even together with a rename.
TEST_F(NativeTreeSyncJournalThemeTest,
       CurrentBaselineKnowsThatThereWasNoTheme) {
  const themes::SpaceTheme first({kTeal, kCoral}, 0);
  Share();
  RemoteEdit(kTeal, std::nullopt);
  workspace().accent_argb = kTeal;
  SetBaseline(/*theme_known=*/true);
  EXPECT_FALSE(Reconcile());
  workspace().name = u"Renamed";
  Edit(first);
  EXPECT_TRUE(Reconcile());
  EXPECT_EQ("Renamed", Shared().name);
  EXPECT_EQ(first, Shared().theme);
}

// This device wrote the shared group last, so a theme edit or its removal made
// before that first reconcile is published, even together with a rename.
TEST_F(NativeTreeSyncJournalThemeTest, OlderBaselinePublishesALocalEdit) {
  const themes::SpaceTheme edited({kCoral, kTeal}, 0);
  workspace().theme = themes::SpaceTheme({kCoral, kViolet}, 0);
  Share();
  SetBaseline(/*theme_known=*/false);
  workspace().name = u"Renamed";
  Edit(edited);
  EXPECT_TRUE(Reconcile());
  EXPECT_EQ("Renamed", Shared().name);
  EXPECT_EQ(edited, Shared().theme);

  SetBaseline(/*theme_known=*/false);
  Edit(std::nullopt);
  EXPECT_TRUE(Reconcile());
  EXPECT_FALSE(Shared().theme);
  EXPECT_EQ(kCoral, Shared().accent_argb);
}

// Over another device's theme, only a later local theme edit is published.
TEST_F(NativeTreeSyncJournalThemeTest, OlderBaselineKeepsTheLaterThemeEdit) {
  const themes::SpaceTheme remote({kCoral, kTeal}, 0);
  const themes::SpaceTheme local({kCoral, kViolet}, 25);
  Share();
  RemoteEdit(kCoral, remote, At() + base::Seconds(10));
  workspace().theme = remote;
  workspace().modified_at = At() + base::Seconds(10);
  SetBaseline(/*theme_known=*/false);

  workspace().theme = local;
  workspace().modified_at = At() + base::Seconds(9);
  EXPECT_TRUE(Reconcile());
  EXPECT_EQ(remote, Shared().theme);

  SetBaseline(/*theme_known=*/false);
  workspace().modified_at = At() + base::Seconds(20);
  EXPECT_TRUE(Reconcile());
  EXPECT_EQ(local, Shared().theme);
}

TEST(NativeTreeSyncJournalTest,
     TemporaryTabTombstonePropagatesToSyncStoreAndConvergesWithoutEcho) {
  SyncStore store_a;
  SyncStore store_b;
  ASSERT_TRUE(store_a.InitializeInMemory());
  ASSERT_TRUE(store_b.InitializeInMemory());
  const base::Uuid device_a = Id(1);
  const base::Uuid device_b = Id(2);
  HybridLogicalClock clock_a(device_a.AsLowercaseString());
  HybridLogicalClock clock_b(device_b.AsLowercaseString());
  NativeTreeSyncJournal journal_a(&store_a);
  NativeTreeSyncJournal journal_b(&store_b);

  const base::Time now = base::Time::Now();
  const tab_tree::Workspace workspace{.id = Id(10),
                                      .name = u"Workspace",
                                      .sort_key = "0",
                                      .created_at = now - base::Seconds(10),
                                      .modified_at = now - base::Seconds(10)};
  const tab_tree::TreeNode temp_page{
      .id = Id(20),
      .workspace_id = workspace.id,
      .type = tab_tree::TreeNodeType::kSavedPage,
      .title = u"Temporary",
      .url = GURL("https://example.test/temp"),
      .sort_key = "@",
      .created_at = now - base::Seconds(10),
      .modified_at = now - base::Seconds(10),
      .is_temporary = true,
      .target_kind = SharedTabTargetKind::kWeb};

  NativeTreeSyncSnapshot native_a;
  native_a.tree.workspaces.push_back(workspace);
  native_a.tree.nodes.push_back(temp_page);
  bool wrote = false;
  ASSERT_TRUE(
      journal_a.ReconcileLocal(native_a, &clock_a, Approved(), Approved(),
                               &wrote));
  ASSERT_TRUE(wrote);
  const auto receipt_a = journal_a.PlanProjection(native_a.tree, Approved());
  ASSERT_TRUE(receipt_a);
  native_a.baseline_receipt = *receipt_a;

  // Deliver initial shared workspace + temporary page to Mac B, plus Mac A's
  // active device/session and live RemoteTabRecord pointing to temp_page.
  std::vector<SyncChange> initial_outbox;
  ASSERT_EQ(Result::kOk, store_a.ReadOutbox(20, &initial_outbox));
  ASSERT_FALSE(initial_outbox.empty());
  std::vector<std::string> ack_ids;
  for (const SyncChange& change : initial_outbox) {
    ack_ids.push_back(change.mutation_id);
  }
  ASSERT_EQ(Result::kOk, store_a.AcknowledgeOutbox(ack_ids));
  ASSERT_EQ(Result::kOk, store_b.ApplyRemoteBatch(
                             {.changes = initial_outbox,
                              .next_change_token = "tok-1"},
                             Approved()));

  auto put_stamped = [&](SyncRecord record) {
    ASSERT_TRUE(StampLocalMutation(/*existing=*/nullptr, &record));
    ASSERT_EQ(Result::kOk, store_b.PutLocalRecord(record));
  };
  put_stamped(DeviceRecord{.id = device_a,
                           .type = DeviceType::kMacDesktop,
                           .display_name = "Mac A",
                           .created_at = now - base::Seconds(10),
                           .last_seen = now,
                           .version = {.stamp = clock_a.Tick(now)}});
  put_stamped(DeviceSessionRecord{.id = Id(31),
                                  .device_id = device_a,
                                  .started_at = now - base::Seconds(10),
                                  .last_seen = now,
                                  .active = true,
                                  .version = {.stamp = clock_a.Tick(now)}});
  put_stamped(RemoteTabRecord{.id = Id(30),
                              .device_id = device_a,
                              .session_id = Id(31),
                              .workspace_id = workspace.id,
                              .url = "https://example.test/temp",
                              .title = "Temporary",
                              .opened_at = now - base::Seconds(10),
                              .last_active = now,
                              .pinned = false,
                              .version = {.stamp = clock_a.Tick(now)},
                              .tree_node_id = temp_page.id,
                              .target_kind = SharedTabTargetKind::kWeb});
  DeviceTabsService device_tabs_b(&store_b, device_b);
  ASSERT_EQ(Result::kOk, device_tabs_b.Refresh());
  ASSERT_EQ(1u, device_tabs_b.GetSnapshot().remote_tabs.size());

  // Mac A closes/deletes the temporary tab, tombstoning the TreeNode.
  native_a.tree.nodes.front().tombstone = true;
  native_a.tree.nodes.front().modified_at = now + base::Seconds(5);
  wrote = false;
  ASSERT_TRUE(
      journal_a.ReconcileLocal(native_a, &clock_a, Approved(), Approved(),
                               &wrote));
  EXPECT_TRUE(wrote);

  SyncRecord record_a;
  ASSERT_EQ(Result::kOk,
            store_a.GetRecord(EntityType::kTreeNode, temp_page.id, &record_a));
  const auto& tombstoned_a = std::get<TreeNodeRecord>(record_a);
  EXPECT_TRUE(tombstoned_a.tombstone);
  EXPECT_TRUE(tombstoned_a.is_temporary);

  std::vector<SyncChange> delete_outbox;
  ASSERT_EQ(Result::kOk, store_a.ReadOutbox(20, &delete_outbox));
  ASSERT_EQ(1u, delete_outbox.size());
  ASSERT_EQ(Result::kOk, store_b.ApplyRemoteBatch(
                             {.changes = delete_outbox,
                              .next_change_token = "tok-2"},
                             Approved()));

  // Mac B's DeviceTabsService immediately drops the stale remote tab row.
  ASSERT_EQ(Result::kOk, device_tabs_b.Refresh());
  EXPECT_TRUE(device_tabs_b.GetSnapshot().remote_tabs.empty());

  // Mac B projects the remote tombstone into its TabTreeSnapshot and does not
  // emit any echo mutation back to SyncStore.
  std::vector<SyncRecord> ws_records;
  std::vector<SyncRecord> node_records;
  ASSERT_EQ(Result::kOk, store_b.GetRecords(EntityType::kWorkspace, &ws_records));
  ASSERT_EQ(Result::kOk,
            store_b.GetRecords(EntityType::kTreeNode, &node_records));
  std::vector<WorkspaceRecord> workspaces_b;
  for (const SyncRecord& rec : ws_records) {
    workspaces_b.push_back(std::get<WorkspaceRecord>(rec));
  }
  std::vector<TreeNodeRecord> nodes_b;
  for (const SyncRecord& rec : node_records) {
    nodes_b.push_back(std::get<TreeNodeRecord>(rec));
  }
  tab_tree::TabTreeSnapshot local_b;
  local_b.workspaces.push_back(workspace);
  local_b.nodes.push_back(temp_page);
  const auto projected_b =
      ReconcileTabTreeRecords(local_b, workspaces_b, nodes_b);
  ASSERT_TRUE(projected_b.has_value());
  ASSERT_EQ(1u, projected_b->nodes.size());
  EXPECT_TRUE(projected_b->nodes.front().tombstone);
  EXPECT_TRUE(projected_b->nodes.front().is_temporary);

  const auto receipt_b = journal_b.PlanProjection(*projected_b, Approved());
  ASSERT_TRUE(receipt_b);
  NativeTreeSyncSnapshot native_b{.tree = *projected_b,
                                  .baseline_receipt = *receipt_b};
  wrote = true;
  ASSERT_TRUE(
      journal_b.ReconcileLocal(native_b, &clock_b, Approved(), Approved(),
                               &wrote));
  EXPECT_FALSE(wrote);
  SyncRecord record_b;
  ASSERT_EQ(Result::kOk,
            store_b.GetRecord(EntityType::kTreeNode, temp_page.id, &record_b));
  EXPECT_TRUE(std::get<TreeNodeRecord>(record_b).tombstone);
}

}  // namespace ahoi::sync
