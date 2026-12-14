// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_sidebar_mirror.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/sync_record_limits.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::importer::arc {

namespace {

base::Uuid Id(const char* value) {
  return base::Uuid::ParseLowercase(value);
}

constexpr char kArcWorkspace[] = "11111111-1111-5111-8111-111111111111";
constexpr char kArcPage[] = "22222222-2222-5222-8222-222222222222";
constexpr char kManualPage[] = "33333333-3333-5333-8333-333333333333";
constexpr char kOtherWorkspace[] = "44444444-4444-5444-8444-444444444444";
constexpr char kOtherPage[] = "55555555-5555-5555-8555-555555555555";
constexpr char kRemovedWorkspace[] = "66666666-6666-5666-8666-666666666666";
constexpr char kRemovedPage[] = "77777777-7777-5777-8777-777777777777";

const base::Time kNow = base::Time::FromSecondsSinceUnixEpoch(1'000'000);

tab_tree::Workspace Workspace(const char* id,
                              std::u16string name,
                              bool tombstone = false) {
  return {
      .id = Id(id),
      .name = std::move(name),
      .sort_key = "0000000000",
      .created_at = base::Time::UnixEpoch(),
      .modified_at = base::Time::UnixEpoch(),
      .tombstone = tombstone,
  };
}

tab_tree::TreeNode Page(const char* id,
                        const char* workspace_id,
                        std::u16string title,
                        bool temporary = false,
                        bool tombstone = false) {
  return {
      .id = Id(id),
      .workspace_id = Id(workspace_id),
      .type = tab_tree::TreeNodeType::kSavedPage,
      .title = std::move(title),
      .url = GURL("https://arc.test/"),
      .sort_key = "0000000000",
      .created_at = base::Time::UnixEpoch(),
      .modified_at = base::Time::UnixEpoch(),
      .tombstone = tombstone,
      .is_temporary = temporary,
  };
}

ArcImportPlan Plan() {
  ArcImportPlan plan;
  plan.tree.workspaces.push_back(Workspace(kArcWorkspace, u"Arc Space"));
  plan.tree.nodes.push_back(
      Page(kArcPage, kArcWorkspace, u"Arc page"));
  return plan;
}

tab_tree::TabTreeSnapshot WithUnmanagedWorkspace() {
  tab_tree::TabTreeSnapshot tree;
  tree.workspaces.push_back(Workspace(kOtherWorkspace, u"Ahoi only"));
  tree.nodes.push_back(Page(kOtherPage, kOtherWorkspace, u"Ahoi page"));
  return tree;
}

ArcSidebarMirrorResult Mirror(const tab_tree::TabTreeSnapshot& current,
                              const ArcImportPlan& plan,
                              std::vector<base::Uuid> owned = {}) {
  return BuildArcSidebarMirrorSnapshot(current, plan, owned, kNow);
}

}  // namespace

TEST(ArcSidebarMirrorTest, AddsArcWorkspaceAndIsIdempotent) {
  const tab_tree::TabTreeSnapshot current = WithUnmanagedWorkspace();
  const ArcSidebarMirrorResult first = Mirror(current, Plan());

  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  EXPECT_TRUE(first.changed);
  ASSERT_EQ(1u, first.added_workspaces);
  ASSERT_EQ(1u, first.added_nodes);
  ASSERT_EQ(2u, first.snapshot.workspaces.size());
  ASSERT_EQ(2u, first.snapshot.nodes.size());
  EXPECT_EQ(u"Ahoi only", first.snapshot.workspaces[0].name);
  EXPECT_EQ(u"Arc Space", first.snapshot.workspaces[1].name);
  ASSERT_EQ(1u, first.owned_workspace_ids.size());
  EXPECT_EQ(Id(kArcWorkspace), first.owned_workspace_ids[0]);

  const ArcSidebarMirrorResult second =
      Mirror(first.snapshot, Plan(), first.owned_workspace_ids);
  EXPECT_EQ(ArcImportStatus::kNoChanges, second.status);
  EXPECT_FALSE(second.changed);
  EXPECT_EQ(first.snapshot, second.snapshot);
}

TEST(ArcSidebarMirrorTest, SyncedPageDescriptorsAreNoChange) {
  const ArcSidebarMirrorResult first = Mirror({}, Plan());
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  tab_tree::TabTreeSnapshot synced = first.snapshot;
  ASSERT_EQ(1u, synced.nodes.size());
  tab_tree::TreeNode& page = synced.nodes[0];
  page.target_kind = sync::SharedTabTargetKind::kWeb;
  page.home_url = page.url;
  page.home_target_kind = sync::SharedTabTargetKind::kWeb;

  const ArcSidebarMirrorResult second =
      Mirror(synced, Plan(), first.owned_workspace_ids);

  EXPECT_EQ(ArcImportStatus::kNoChanges, second.status);
  EXPECT_FALSE(second.changed);
  EXPECT_EQ(0u, second.updated_nodes);
  EXPECT_EQ(synced, second.snapshot);
}

TEST(ArcSidebarMirrorTest, LocalOnlyTargetOnAnArcPageIsHealed) {
  const ArcSidebarMirrorResult first = Mirror({}, Plan());
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  tab_tree::TabTreeSnapshot synced = first.snapshot;
  ASSERT_EQ(1u, synced.nodes.size());
  synced.nodes[0].target_kind = sync::SharedTabTargetKind::kLocalOnly;
  synced.nodes[0].local_scheme = "chrome";

  const ArcSidebarMirrorResult second =
      Mirror(synced, Plan(), first.owned_workspace_ids);

  ASSERT_EQ(ArcImportStatus::kOk, second.status);
  EXPECT_EQ(1u, second.updated_nodes);
  ASSERT_EQ(1u, second.snapshot.nodes.size());
  EXPECT_FALSE(second.snapshot.nodes[0].target_kind.has_value());
  EXPECT_FALSE(second.snapshot.nodes[0].local_scheme.has_value());
}

TEST(ArcSidebarMirrorTest, AnotherHomeOnAnArcPageIsCleared) {
  const ArcSidebarMirrorResult first = Mirror({}, Plan());
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  tab_tree::TabTreeSnapshot synced = first.snapshot;
  ASSERT_EQ(1u, synced.nodes.size());
  synced.nodes[0].home_url = GURL("https://arc.test/other-home");
  synced.nodes[0].home_target_kind = sync::SharedTabTargetKind::kWeb;

  const ArcSidebarMirrorResult second =
      Mirror(synced, Plan(), first.owned_workspace_ids);

  ASSERT_EQ(ArcImportStatus::kOk, second.status);
  EXPECT_EQ(1u, second.updated_nodes);
  ASSERT_EQ(1u, second.snapshot.nodes.size());
  EXPECT_TRUE(second.snapshot.nodes[0].home_url.is_empty());
}

TEST(ArcSidebarMirrorTest, LocalOnlyHomeOnAnArcPageIsCleared) {
  const ArcSidebarMirrorResult first = Mirror({}, Plan());
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  tab_tree::TabTreeSnapshot synced = first.snapshot;
  ASSERT_EQ(1u, synced.nodes.size());
  synced.nodes[0].home_target_kind = sync::SharedTabTargetKind::kLocalOnly;
  synced.nodes[0].home_local_scheme = "chrome";

  const ArcSidebarMirrorResult second =
      Mirror(synced, Plan(), first.owned_workspace_ids);

  ASSERT_EQ(ArcImportStatus::kOk, second.status);
  EXPECT_EQ(1u, second.updated_nodes);
  ASSERT_EQ(1u, second.snapshot.nodes.size());
  EXPECT_FALSE(second.snapshot.nodes[0].home_target_kind.has_value());
  EXPECT_FALSE(second.snapshot.nodes[0].home_local_scheme.has_value());
}

TEST(ArcSidebarMirrorTest, WorkspaceNameCutBySyncIsNoChange) {
  ArcImportPlan plan = Plan();
  plan.tree.workspaces[0].name =
      std::u16string(sync::kMaxSyncWorkspaceNameBytes + 40, u'a');
  const ArcSidebarMirrorResult first = Mirror({}, plan);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_EQ(1u, first.snapshot.workspaces.size());
  EXPECT_EQ(sync::kMaxSyncWorkspaceNameBytes,
            first.snapshot.workspaces[0].name.size());

  const ArcSidebarMirrorResult second =
      Mirror(first.snapshot, plan, first.owned_workspace_ids);

  EXPECT_EQ(ArcImportStatus::kNoChanges, second.status);
  EXPECT_EQ(0u, second.updated_workspaces);
  EXPECT_EQ(first.snapshot, second.snapshot);
}

TEST(ArcSidebarMirrorTest, ChangedArcUrlClearsThePreviousDescriptors) {
  const ArcSidebarMirrorResult first = Mirror({}, Plan());
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  tab_tree::TabTreeSnapshot synced = first.snapshot;
  ASSERT_EQ(1u, synced.nodes.size());
  tab_tree::TreeNode& page = synced.nodes[0];
  page.target_kind = sync::SharedTabTargetKind::kWeb;
  page.home_url = page.url;
  page.home_target_kind = sync::SharedTabTargetKind::kWeb;
  page.modified_at = kNow - base::Minutes(1);
  ArcImportPlan moved = Plan();
  moved.tree.nodes[0].url = GURL("https://arc.test/moved");

  const ArcSidebarMirrorResult second =
      Mirror(synced, moved, first.owned_workspace_ids);

  ASSERT_EQ(ArcImportStatus::kOk, second.status);
  ASSERT_EQ(1u, second.snapshot.nodes.size());
  const tab_tree::TreeNode& updated = second.snapshot.nodes[0];
  EXPECT_EQ(GURL("https://arc.test/moved"), updated.url);
  EXPECT_FALSE(updated.target_kind.has_value());
  EXPECT_TRUE(updated.home_url.is_empty());
  EXPECT_FALSE(updated.home_target_kind.has_value());
  EXPECT_EQ(kNow, updated.modified_at);
}

TEST(ArcSidebarMirrorTest, OverwritesManualSidebarRowsInSharedWorkspace) {
  tab_tree::TabTreeSnapshot current = WithUnmanagedWorkspace();
  current.workspaces.push_back(Workspace(kArcWorkspace, u"Renamed locally"));
  current.nodes.push_back(Page(kArcPage, kArcWorkspace, u"Old title"));
  current.nodes.push_back(Page(kManualPage, kArcWorkspace, u"Manual save"));

  const ArcSidebarMirrorResult result = Mirror(
      current, Plan(), {Id(kArcWorkspace)});

  ASSERT_EQ(ArcImportStatus::kOk, result.status);
  EXPECT_EQ(1u, result.updated_workspaces);
  EXPECT_EQ(1u, result.updated_nodes);
  EXPECT_EQ(1u, result.removed_nodes);
  const auto arc_workspace = std::ranges::find(
      result.snapshot.workspaces, Id(kArcWorkspace),
      &tab_tree::Workspace::id);
  ASSERT_NE(result.snapshot.workspaces.end(), arc_workspace);
  EXPECT_EQ(u"Arc Space", arc_workspace->name);
  const auto arc_page = std::ranges::find(result.snapshot.nodes, Id(kArcPage),
                                          &tab_tree::TreeNode::id);
  ASSERT_NE(result.snapshot.nodes.end(), arc_page);
  EXPECT_EQ(u"Arc page", arc_page->title);
  const auto manual = std::ranges::find(result.snapshot.nodes, Id(kManualPage),
                                        &tab_tree::TreeNode::id);
  ASSERT_NE(result.snapshot.nodes.end(), manual);
  EXPECT_TRUE(manual->tombstone);
}

TEST(ArcSidebarMirrorTest, KeepsOpenTemporaryPages) {
  tab_tree::TabTreeSnapshot current;
  current.workspaces.push_back(Workspace(kArcWorkspace, u"Arc Space"));
  current.nodes.push_back(Page(kManualPage, kArcWorkspace, u"Open tab",
                               /*temporary=*/true));

  const ArcSidebarMirrorResult result =
      Mirror(current, Plan(), {Id(kArcWorkspace)});

  ASSERT_EQ(ArcImportStatus::kOk, result.status);
  EXPECT_EQ(0u, result.removed_nodes);
  const auto open = std::ranges::find(result.snapshot.nodes, Id(kManualPage),
                                      &tab_tree::TreeNode::id);
  ASSERT_NE(result.snapshot.nodes.end(), open);
  EXPECT_FALSE(open->tombstone);
  EXPECT_TRUE(open->is_temporary);
}

TEST(ArcSidebarMirrorTest, DefersRemovalWhileWorkspaceHasOpenTabs) {
  tab_tree::TabTreeSnapshot current;
  current.workspaces.push_back(Workspace(kRemovedWorkspace, u"Old space"));
  current.nodes.push_back(Page(kRemovedPage, kRemovedWorkspace, u"Open tab",
                               /*temporary=*/true));

  const ArcSidebarMirrorResult result =
      Mirror(current, Plan(), {Id(kRemovedWorkspace)});

  ASSERT_EQ(ArcImportStatus::kOk, result.status);
  EXPECT_TRUE(result.changed);
  EXPECT_EQ(1u, result.added_workspaces);
  EXPECT_EQ(1u, result.deferred_workspaces);
  EXPECT_EQ(0u, result.removed_workspaces);
  ASSERT_EQ(2u, result.owned_workspace_ids.size());
  EXPECT_EQ(Id(kArcWorkspace), result.owned_workspace_ids[0]);
  EXPECT_EQ(Id(kRemovedWorkspace), result.owned_workspace_ids[1]);
  const auto old = std::ranges::find(result.snapshot.workspaces,
                                     Id(kRemovedWorkspace),
                                     &tab_tree::Workspace::id);
  ASSERT_NE(result.snapshot.workspaces.end(), old);
  EXPECT_FALSE(old->tombstone);
}

TEST(ArcSidebarMirrorTest, RemovesClosedWorkspaceAndKeepsItUnmanaged) {
  tab_tree::TabTreeSnapshot current;
  current.workspaces.push_back(Workspace(kRemovedWorkspace, u"Old space"));
  current.nodes.push_back(Page(kRemovedPage, kRemovedWorkspace, u"Saved"));

  const ArcSidebarMirrorResult result =
      Mirror(current, Plan(), {Id(kRemovedWorkspace)});

  ASSERT_EQ(ArcImportStatus::kOk, result.status);
  EXPECT_EQ(1u, result.removed_workspaces);
  EXPECT_EQ(0u, result.deferred_workspaces);
  const auto old = std::ranges::find(result.snapshot.workspaces,
                                     Id(kRemovedWorkspace),
                                     &tab_tree::Workspace::id);
  ASSERT_NE(result.snapshot.workspaces.end(), old);
  EXPECT_TRUE(old->tombstone);
  const auto old_page = std::ranges::find(result.snapshot.nodes,
                                          Id(kRemovedPage),
                                          &tab_tree::TreeNode::id);
  ASSERT_NE(result.snapshot.nodes.end(), old_page);
  EXPECT_TRUE(old_page->tombstone);
  ASSERT_EQ(1u, result.owned_workspace_ids.size());
  EXPECT_EQ(Id(kArcWorkspace), result.owned_workspace_ids[0]);
}

TEST(ArcSidebarMirrorTest, RevivesTombstonedArcWorkspaceAndPage) {
  tab_tree::TabTreeSnapshot current;
  current.workspaces.push_back(
      Workspace(kArcWorkspace, u"Arc Space", /*tombstone=*/true));
  current.nodes.push_back(Page(kArcPage, kArcWorkspace, u"Arc page",
                               /*temporary=*/false, /*tombstone=*/true));

  const ArcSidebarMirrorResult result =
      Mirror(current, Plan(), {Id(kArcWorkspace)});

  ASSERT_EQ(ArcImportStatus::kOk, result.status);
  EXPECT_EQ(1u, result.updated_workspaces);
  EXPECT_EQ(1u, result.updated_nodes);
  const auto workspace = std::ranges::find(result.snapshot.workspaces,
                                           Id(kArcWorkspace),
                                           &tab_tree::Workspace::id);
  ASSERT_NE(result.snapshot.workspaces.end(), workspace);
  EXPECT_FALSE(workspace->tombstone);
  const auto page = std::ranges::find(result.snapshot.nodes, Id(kArcPage),
                                      &tab_tree::TreeNode::id);
  ASSERT_NE(result.snapshot.nodes.end(), page);
  EXPECT_FALSE(page->tombstone);
}

}  // namespace ahoi::importer::arc
