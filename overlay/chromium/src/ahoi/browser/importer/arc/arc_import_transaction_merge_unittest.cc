// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_transaction.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/check.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::importer::arc {

namespace {

base::Uuid Id(const char* value) {
  return base::Uuid::ParseLowercase(value);
}

tab_tree::Workspace Workspace(base::Uuid id, std::u16string name) {
  return {
      .id = id,
      .name = std::move(name),
      .sort_key = "0000000000",
      .created_at = base::Time::UnixEpoch(),
      .modified_at = base::Time::UnixEpoch(),
  };
}

tab_tree::TreeNode Folder(base::Uuid id,
                          base::Uuid workspace_id,
                          std::u16string title,
                          std::optional<base::Uuid> parent_id = std::nullopt) {
  return {
      .id = id,
      .workspace_id = workspace_id,
      .parent_id = parent_id,
      .type = tab_tree::TreeNodeType::kFolder,
      .title = std::move(title),
      .icon = u"folder",
      .sort_key = "0000000000",
      .created_at = base::Time::UnixEpoch(),
      .modified_at = base::Time::UnixEpoch(),
  };
}

tab_tree::TreeNode Page(base::Uuid id,
                        base::Uuid workspace_id,
                        std::u16string title,
                        std::optional<base::Uuid> parent_id = std::nullopt) {
  return {
      .id = id,
      .workspace_id = workspace_id,
      .parent_id = parent_id,
      .type = tab_tree::TreeNodeType::kSavedPage,
      .title = std::move(title),
      .url = GURL("https://import.test/"),
      .sort_key = "0000000001",
      .created_at = base::Time::UnixEpoch(),
      .modified_at = base::Time::UnixEpoch(),
  };
}

ArcImportPlan ImportPlan(std::u16string workspace_name = u"Arc") {
  const base::Uuid workspace_id = Id("11111111-1111-5111-8111-111111111111");
  const base::Uuid folder_id = Id("22222222-2222-5222-8222-222222222222");
  const base::Uuid first_page_id = Id("33333333-3333-5333-8333-333333333333");
  const base::Uuid second_page_id = Id("44444444-4444-5444-8444-444444444444");
  ArcImportPlan plan;
  plan.tree.workspaces.push_back(
      Workspace(workspace_id, std::move(workspace_name)));
  plan.tree.nodes.push_back(Folder(folder_id, workspace_id, u"Split"));
  plan.tree.nodes.push_back(
      Page(first_page_id, workspace_id, u"First", folder_id));
  plan.tree.nodes.push_back(
      Page(second_page_id, workspace_id, u"Second", folder_id));
  plan.splits.push_back({
      .split_id = Id("55555555-5555-5555-8555-555555555555"),
      .member_node_ids = {first_page_id, second_page_id},
      .orientation = ArcSplitOrientation::kHorizontal,
      .focused_member_node_id = second_page_id,
      .normalized_ratios = {0.4, 0.6},
  });
  plan.stats.imported_workspace_count = 1;
  plan.stats.imported_folder_count = 1;
  plan.stats.imported_page_count = 2;
  plan.stats.imported_split_count = 1;
  return plan;
}

tab_tree::TabTreeSnapshot ExistingTree(std::u16string workspace_name) {
  const base::Uuid workspace_id = Id("aaaaaaaa-aaaa-5aaa-8aaa-aaaaaaaaaaaa");
  tab_tree::TabTreeSnapshot tree;
  tree.workspaces.push_back(Workspace(workspace_id, std::move(workspace_name)));
  tree.nodes.push_back(Page(Id("bbbbbbbb-bbbb-5bbb-8bbb-bbbbbbbbbbbb"),
                            workspace_id, u"Existing"));
  return tree;
}

const tab_tree::TreeNode& NodeById(const tab_tree::TabTreeSnapshot& tree,
                                   const base::Uuid& id) {
  const auto node = std::ranges::find(tree.nodes, id, &tab_tree::TreeNode::id);
  CHECK(node != tree.nodes.end());
  return *node;
}

// #132: Arc renamed an already imported page and added one. The plan for the
// second import, from the same deterministic identities.
ArcImportPlan ChangedPlan() {
  ArcImportPlan plan = ImportPlan();
  plan.tree.nodes[1].title = u"First (renamed in Arc)";
  plan.tree.nodes.push_back(Page(Id("66666666-6666-5666-8666-666666666666"),
                                 plan.tree.workspaces.front().id, u"Third",
                                 plan.tree.nodes.front().id));
  plan.tree.nodes.back().sort_key = "0000000002";
  return plan;
}

TEST(ArcImportTransactionTest, ChangedEarlierImportMergesWithoutOverwrite) {
  const ArcImportMergeResult first =
      MergeArcImportPlan({}, ImportPlan(), ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  const tab_tree::TabTreeSnapshot current = *first.merged_tree;
  const ArcImportPlan plan = ChangedPlan();

  for (ArcConflictResolution policy :
       {ArcConflictResolution::kRename, ArcConflictResolution::kSkip,
        ArcConflictResolution::kMerge}) {
    const ArcImportMergeResult merged =
        MergeArcImportPlan(current, plan, policy);

    ASSERT_EQ(ArcImportStatus::kOk, merged.status);
    ASSERT_TRUE(merged.merged_tree);
    ASSERT_TRUE(merged.applied_plan);
    // Nothing is removed or rewritten; the new Arc page is added.
    ASSERT_EQ(current.nodes.size() + 1, merged.merged_tree->nodes.size());
    for (const tab_tree::TreeNode& node : current.nodes) {
      EXPECT_EQ(node, NodeById(*merged.merged_tree, node.id));
    }
    EXPECT_EQ(current.workspaces, merged.merged_tree->workspaces);
    EXPECT_EQ(plan.tree.nodes.back(),
              NodeById(*merged.merged_tree, plan.tree.nodes.back().id));
    const ArcImportStats& stats = merged.applied_plan->stats;
    EXPECT_EQ(1u, stats.imported_page_count);
    EXPECT_EQ(1u, stats.preserved_item_count);
    EXPECT_EQ(0u, stats.replaced_item_count);
    EXPECT_EQ(2u, stats.deduplicated_item_count);
    // The split over the kept local row is not rebuilt.
    EXPECT_TRUE(merged.applied_plan->splits.empty());
  }
}

TEST(ArcImportTransactionTest, ConfirmedReplaceOverwritesOnlyChangedRows) {
  const ArcImportMergeResult first =
      MergeArcImportPlan({}, ImportPlan(), ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  tab_tree::TabTreeSnapshot current = *first.merged_tree;
  // A row that exists only in Ahoi stays, even when replacing.
  const tab_tree::TreeNode local_only =
      Page(Id("77777777-7777-5777-8777-777777777777"),
           current.workspaces.front().id, u"Only in Ahoi");
  current.nodes.push_back(local_only);
  const ArcImportPlan plan = ChangedPlan();
  // Local-only page state of a replaced row stays.
  std::ranges::find(current.nodes, plan.tree.nodes[1].id,
                    &tab_tree::TreeNode::id)
      ->is_temporary = true;
  const tab_tree::TreeNode& before = NodeById(current, plan.tree.nodes[1].id);

  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kReplace);

  ASSERT_EQ(ArcImportStatus::kOk, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  ASSERT_EQ(current.nodes.size() + 1, merged.merged_tree->nodes.size());
  EXPECT_EQ(local_only, NodeById(*merged.merged_tree, local_only.id));
  const tab_tree::TreeNode& replaced =
      NodeById(*merged.merged_tree, plan.tree.nodes[1].id);
  EXPECT_EQ(u"First (renamed in Arc)", replaced.title);
  EXPECT_TRUE(replaced.is_temporary);
  EXPECT_EQ(before.created_at, replaced.created_at);
  EXPECT_GT(replaced.modified_at, before.modified_at);
  const ArcImportStats& stats = merged.applied_plan->stats;
  EXPECT_EQ(1u, stats.replaced_item_count);
  EXPECT_EQ(0u, stats.preserved_item_count);
  EXPECT_EQ(1u, stats.imported_page_count);
  EXPECT_EQ(1u, merged.applied_plan->splits.size());
  EXPECT_EQ(1u, stats.imported_split_count);
}

TEST(ArcImportTransactionTest, MovedLocalFolderKeepsNewArcRowsBelowIt) {
  tab_tree::TabTreeSnapshot current = ExistingTree(u"Existing");
  ArcImportPlan plan = ImportPlan(u"Arc");
  tab_tree::TreeNode moved = plan.tree.nodes.front();
  moved.workspace_id = current.workspaces.front().id;
  moved.title = u"Moved and renamed in Ahoi";
  current.nodes.push_back(moved);
  const tab_tree::TabTreeSnapshot unchanged = current;

  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kRename);

  ASSERT_EQ(ArcImportStatus::kOk, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  EXPECT_EQ(unchanged, current);
  EXPECT_EQ(moved, NodeById(*merged.merged_tree, moved.id));
  for (size_t index = 1; index < plan.tree.nodes.size(); ++index) {
    const tab_tree::TreeNode& page =
        NodeById(*merged.merged_tree, plan.tree.nodes[index].id);
    EXPECT_EQ(moved.id, page.parent_id);
    EXPECT_EQ(moved.workspace_id, page.workspace_id);
  }
  EXPECT_EQ(1u, merged.applied_plan->stats.preserved_item_count);
  EXPECT_EQ(2u, merged.applied_plan->stats.imported_page_count);
  // The space continues where its rows are; no empty workspace "Arc".
  EXPECT_EQ(current.workspaces, merged.merged_tree->workspaces);
  EXPECT_EQ(0u, merged.applied_plan->stats.imported_workspace_count);
  EXPECT_EQ(0u, merged.renamed_workspace_count);
}

TEST(ArcImportTransactionTest, EarlierMergedImportContinuesInItsWorkspace) {
  const tab_tree::TabTreeSnapshot existing = ExistingTree(u"Arc");
  const ArcImportMergeResult first = MergeArcImportPlan(
      existing, ImportPlan(u"Arc"), ArcConflictResolution::kMerge);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  const tab_tree::TabTreeSnapshot current = *first.merged_tree;
  const ArcImportPlan plan = ChangedPlan();

  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kRename);

  ASSERT_EQ(ArcImportStatus::kOk, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  // No duplicate "Arc (Arc)" workspace; unchanged rows are not counted kept.
  EXPECT_EQ(current.workspaces, merged.merged_tree->workspaces);
  for (const tab_tree::TreeNode& node : current.nodes) {
    EXPECT_EQ(node, NodeById(*merged.merged_tree, node.id));
  }
  const tab_tree::TreeNode& third =
      NodeById(*merged.merged_tree, plan.tree.nodes.back().id);
  EXPECT_EQ(existing.workspaces.front().id, third.workspace_id);
  const ArcImportStats& stats = merged.applied_plan->stats;
  EXPECT_EQ(0u, stats.imported_workspace_count);
  EXPECT_EQ(1u, stats.deduplicated_workspace_count);
  EXPECT_EQ(1u, stats.preserved_item_count);
  EXPECT_EQ(2u, stats.deduplicated_item_count);
  EXPECT_EQ(1u, stats.imported_page_count);
  EXPECT_EQ(0u, merged.renamed_workspace_count);
}

TEST(ArcImportTransactionTest, NewArcSpaceWithAMovedTabIsStillCreated) {
  const ArcImportMergeResult first = MergeArcImportPlan(
      ExistingTree(u"Arc"), ImportPlan(u"Arc"), ArcConflictResolution::kMerge);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  const tab_tree::TabTreeSnapshot current = *first.merged_tree;
  // Arc got a new space; an imported tab moved there and one tab is new.
  ArcImportPlan plan = ImportPlan(u"Arc");
  plan.splits.clear();
  const base::Uuid space_id = Id("88888888-8888-5888-8888-888888888888");
  plan.tree.workspaces.push_back(Workspace(space_id, u"Neu"));
  plan.tree.nodes[1].workspace_id = space_id;
  plan.tree.nodes[1].parent_id.reset();
  plan.tree.nodes.push_back(
      Page(Id("99999999-9999-5999-8999-999999999999"), space_id, u"Fresh"));

  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kRename);

  ASSERT_EQ(ArcImportStatus::kOk, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  ASSERT_EQ(current.workspaces.size() + 1,
            merged.merged_tree->workspaces.size());
  // The merged tree is in the store's export order (sort key, then id).
  EXPECT_TRUE(std::ranges::any_of(merged.merged_tree->workspaces,
                                  [&](const tab_tree::Workspace &workspace) {
                                    return workspace.id == space_id &&
                                           !workspace.tombstone;
                                  }));
  EXPECT_EQ(space_id,
            NodeById(*merged.merged_tree, plan.tree.nodes.back().id)
                .workspace_id);
  for (const tab_tree::TreeNode& node : current.nodes) {
    EXPECT_EQ(node, NodeById(*merged.merged_tree, node.id));
  }
  EXPECT_EQ(1u, merged.merged_workspace_count);
  EXPECT_EQ(1u, merged.applied_plan->stats.imported_workspace_count);
  EXPECT_EQ(1u, merged.applied_plan->stats.preserved_item_count);
}

TEST(ArcImportTransactionTest, LocallyDeletedRowsStayDeleted) {
  const ArcImportMergeResult first =
      MergeArcImportPlan({}, ImportPlan(), ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  tab_tree::TabTreeSnapshot current = *first.merged_tree;
  for (tab_tree::TreeNode& node : current.nodes) {
    node.tombstone = true;
  }
  const ArcImportPlan plan = ChangedPlan();

  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kRename);

  // The new Arc page belongs below the deleted folder and stays out too.
  ASSERT_EQ(ArcImportStatus::kNoChanges, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  EXPECT_EQ(current, *merged.merged_tree);
  EXPECT_FALSE(merged.changed);
  EXPECT_EQ(4u, merged.applied_plan->stats.preserved_item_count);
  EXPECT_EQ(0u, merged.applied_plan->stats.imported_page_count);
  EXPECT_TRUE(merged.applied_plan->tree.nodes.empty());
  EXPECT_TRUE(merged.applied_plan->splits.empty());
}

TEST(ArcImportTransactionTest, WorkspaceRenamedInArcIsKeptUnlessReplaced) {
  const ArcImportMergeResult first =
      MergeArcImportPlan({}, ImportPlan(u"Arc"), ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree);
  const ArcImportPlan plan = ImportPlan(u"Arc today");

  const ArcImportMergeResult kept =
      MergeArcImportPlan(*first.merged_tree, plan,
                         ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kNoChanges, kept.status);
  ASSERT_TRUE(kept.merged_tree);
  ASSERT_TRUE(kept.applied_plan);
  EXPECT_EQ(*first.merged_tree, *kept.merged_tree);
  EXPECT_EQ(1u, kept.applied_plan->stats.preserved_item_count);

  const ArcImportMergeResult replaced =
      MergeArcImportPlan(*first.merged_tree, plan,
                         ArcConflictResolution::kReplace);
  ASSERT_EQ(ArcImportStatus::kOk, replaced.status);
  ASSERT_TRUE(replaced.merged_tree);
  ASSERT_TRUE(replaced.applied_plan);
  ASSERT_EQ(1u, replaced.merged_tree->workspaces.size());
  EXPECT_EQ(u"Arc today", replaced.merged_tree->workspaces.front().name);
  EXPECT_EQ(first.merged_tree->nodes, replaced.merged_tree->nodes);
  EXPECT_EQ(1u, replaced.applied_plan->stats.replaced_item_count);
}

TEST(ArcImportTransactionTest, SameSnapshotSecondMergeIsDeterministicNoOp) {
  const ArcImportPlan plan = ImportPlan();
  const ArcImportMergeResult first =
      MergeArcImportPlan({}, plan, ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, first.status);
  ASSERT_TRUE(first.merged_tree.has_value());

  const ArcImportMergeResult second = MergeArcImportPlan(
      *first.merged_tree, plan, ArcConflictResolution::kRename);

  ASSERT_EQ(ArcImportStatus::kNoChanges, second.status);
  ASSERT_TRUE(second.merged_tree.has_value());
  EXPECT_EQ(*first.merged_tree, *second.merged_tree);
  EXPECT_FALSE(second.changed);
}

TEST(ArcImportTransactionTest,
     CanonicalMergeMatchesStoreReadbackAndPreservesUndoAndSourceOrdering) {
  using Store = tab_tree::TabTreeStore;
  const base::Uuid existing_workspace_id =
      Id("aaaaaaaa-aaaa-5aaa-8aaa-aaaaaaaaaaaa");
  const base::Uuid existing_folder_id =
      Id("eeeeeeee-eeee-5eee-8eee-eeeeeeeeeeee");
  // This node sorts BETWEEN the imported members, not before/after the entire
  // source plan. The existing folder sorts after its child, exercising the
  // store's parent-safe replacement independently of export ordering.
  const base::Uuid existing_page_id =
      Id("35000000-0000-5000-8000-000000000000");
  auto workspace = Workspace(existing_workspace_id, u"Existing workspace");
  workspace.sort_key = "z-existing";
  workspace.icon = u"W";
  workspace.accent_argb = 0xff4682b4u;
  auto folder =
      Folder(existing_folder_id, existing_workspace_id, u"Existing folder");
  folder.icon = u"code";
  folder.accent_argb = 0xff77aaccu;
  const auto original_page = Page(existing_page_id, existing_workspace_id,
                                  u"Before rename", existing_folder_id);
  tab_tree::TabTreeSnapshot seed;
  seed.workspaces = {workspace};
  seed.nodes = {folder, original_page};
  Store store;
  ASSERT_TRUE(store.InitializeInMemory());
  ASSERT_EQ(Store::Result::kOk, store.ReplaceWithSnapshot(seed));
  ASSERT_EQ(Store::Result::kOk,
            store.RenameNode(existing_page_id, u"After rename",
                             base::Time::UnixEpoch() + base::Seconds(30)));
  tab_tree::TabTreeSnapshot current;
  ASSERT_EQ(Store::Result::kOk, store.ExportSnapshot(&current));
  ASSERT_EQ(1u, current.undo_operations.size());
  const tab_tree::TabTreeSnapshot unchanged_current = current;

  ArcImportPlan plan = ImportPlan(u"Imported workspace");
  plan.tree.workspaces.front().sort_key = "a-imported";
  // Source projection order and split member order are separate from the
  // canonical persistence vector; neither may be silently sorted in-place.
  std::ranges::reverse(plan.tree.nodes);
  std::ranges::reverse(plan.splits.front().member_node_ids);
  std::ranges::reverse(plan.splits.front().normalized_ratios);
  const ArcImportPlan unchanged_plan = plan;
  const ArcImportMergeResult merged =
      MergeArcImportPlan(current, plan, ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, merged.status);
  ASSERT_TRUE(merged.merged_tree);
  ASSERT_TRUE(merged.applied_plan);
  EXPECT_EQ(unchanged_current, current);
  EXPECT_EQ(unchanged_plan, plan);
  EXPECT_EQ(plan.tree, merged.applied_plan->tree);
  EXPECT_EQ(plan.splits, merged.applied_plan->splits);
  EXPECT_EQ(current.undo_operations, merged.merged_tree->undo_operations);
  ASSERT_EQ(2u, merged.merged_tree->workspaces.size());
  EXPECT_EQ(plan.tree.workspaces.front(), merged.merged_tree->workspaces.front());
  EXPECT_EQ(workspace, merged.merged_tree->workspaces.back());
  ASSERT_EQ(5u, merged.merged_tree->nodes.size());
  EXPECT_EQ(existing_page_id, merged.merged_tree->nodes[2].id);
  for (const auto& node : current.nodes) {
    const auto actual = std::ranges::find(merged.merged_tree->nodes, node.id,
                                          &tab_tree::TreeNode::id);
    ASSERT_NE(merged.merged_tree->nodes.end(), actual);
    EXPECT_EQ(node, *actual);
  }
  for (const auto& node : plan.tree.nodes) {
    const auto actual = std::ranges::find(merged.merged_tree->nodes, node.id,
                                          &tab_tree::TreeNode::id);
    ASSERT_NE(merged.merged_tree->nodes.end(), actual);
    EXPECT_EQ(node, *actual);
  }

  ASSERT_EQ(Store::Result::kOk, store.ReplaceWithSnapshot(*merged.merged_tree));
  tab_tree::TabTreeSnapshot durable;
  ASSERT_EQ(Store::Result::kOk, store.ExportSnapshot(&durable));
  EXPECT_EQ(*merged.merged_tree, durable);
  const ArcImportMergeResult replay =
      MergeArcImportPlan(durable, plan, ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kNoChanges, replay.status);
  ASSERT_TRUE(replay.merged_tree);
  ASSERT_TRUE(replay.applied_plan);
  EXPECT_FALSE(replay.changed);
  EXPECT_EQ(durable, *replay.merged_tree);
  EXPECT_EQ(plan.splits, replay.applied_plan->splits);

  // The preserved undo operation still restores only the original local page,
  // without deleting or rewriting any of the imported rows.
  ASSERT_EQ(Store::Result::kOk, store.UndoLastMutation());
  tab_tree::TreeNode restored;
  ASSERT_EQ(Store::Result::kOk, store.GetNode(existing_page_id, &restored));
  EXPECT_EQ(original_page, restored);
  ASSERT_EQ(Store::Result::kOk, store.ExportSnapshot(&durable));
  EXPECT_EQ(5u, durable.nodes.size());
  for (const auto& node : plan.tree.nodes) {
    ASSERT_EQ(Store::Result::kOk, store.GetNode(node.id, &restored));
    EXPECT_EQ(node, restored);
  }
}

TEST(ArcImportTransactionTest, InvalidPlanFailsClosedWithoutCandidateTree) {
  ArcImportPlan plan = ImportPlan();
  plan.tree.nodes.back().parent_id = Id("dddddddd-dddd-5ddd-8ddd-dddddddddddd");

  const ArcImportMergeResult merged = MergeArcImportPlan(
      ExistingTree(u"Existing"), plan, ArcConflictResolution::kRename);

  EXPECT_EQ(ArcImportStatus::kTransactionFailed, merged.status);
  EXPECT_FALSE(merged.merged_tree.has_value());
  EXPECT_FALSE(merged.applied_plan.has_value());
}

}  // namespace

}  // namespace ahoi::importer::arc
