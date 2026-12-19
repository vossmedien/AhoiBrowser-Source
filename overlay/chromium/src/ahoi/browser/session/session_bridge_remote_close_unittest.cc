// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/session/group_page_close.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/test/test_render_frame_host.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/mojom/frame/sudden_termination_disabler_type.mojom.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

using test_support::MakeSavedPage;
using test_support::SessionBridgeTest;

class SessionBridgeRemoteCloseTest : public SessionBridgeTest {
 protected:
  tabs::TabInterface* AddTemporaryTab(const char* url) {
    AddTab(browser(), GURL(url));
    tabs::TabInterface* tab = browser()->GetTabStripModel()->GetActiveTab();
    task_environment()->RunUntilIdle();
    return tab;
  }

  void ApplyRemoteTombstones(
      const std::set<base::Uuid>& tombstoned_node_ids,
      const std::string& receipt,
      base::OnceClosure on_persisted_before_idle = {}) {
    FlushPersistence();
    tab_tree::TabTreeSnapshot snapshot;
    std::string current_receipt;
    ASSERT_TRUE(
        bridge_->ExportTabTreeSyncSnapshot(&snapshot, &current_receipt));
    for (tab_tree::TreeNode& node : snapshot.nodes) {
      if (tombstoned_node_ids.contains(node.id)) {
        node.tombstone = true;
        node.modified_at += base::Seconds(5);
      }
    }
    base::RunLoop applied;
    tab_tree::TabTreeStore::Result apply_result =
        tab_tree::TabTreeStore::Result::kDatabaseError;
    bridge_->ApplySyncedTabTreeSnapshotWithReceipt(
        std::move(snapshot), receipt, base::BindRepeating([] { return true; }),
        base::BindOnce(
            [](base::RunLoop* loop,
               tab_tree::TabTreeStore::Result* out_result,
               base::OnceClosure hook,
               tab_tree::TabTreeStore::Result result) {
              *out_result = result;
              if (hook) {
                std::move(hook).Run();
              }
              loop->Quit();
            },
            &applied, &apply_result, std::move(on_persisted_before_idle)));
    applied.Run();
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, apply_result);
    task_environment()->RunUntilIdle();
  }

  void SetBeforeUnloadHandler(tabs::TabInterface* tab, bool enabled) {
    auto* frame = static_cast<content::TestRenderFrameHost*>(
        tab->GetContents()->GetPrimaryMainFrame());
    ASSERT_TRUE(frame->IsTestRenderFrameHost());
    frame->SuddenTerminationDisablerChanged(
        enabled,
        blink::mojom::SuddenTerminationDisablerType::kBeforeUnloadHandler);
  }
};

TEST_F(SessionBridgeRemoteCloseTest,
       ExplicitReactivationRejoinsWithFreshTemporaryIdentity) {
  auto* page = AddTemporaryTab("https://example.test/keep-open");
  const auto old_id = bridge_->SaveTabAtWorkspaceRoot(browser(), page);
  ASSERT_TRUE(old_id);
  auto* anchor = AddTemporaryTab("https://example.test/anchor");
  ApplyRemoteTombstones({*old_id}, "receipt-saved-to-temporary");
  ASSERT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(page));
  bridge_->RejoinTemporaryTabOnUserActivation(page);
  task_environment()->RunUntilIdle();
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(page));
  auto* model = browser()->GetTabStripModel();
  ASSERT_EQ(anchor, model->GetActiveTab());
  model->ActivateTabAt(model->GetIndexOfTab(page));
  bridge_->RejoinTemporaryTabOnUserActivation(page);
  task_environment()->RunUntilIdle();
  const auto fresh_id = bridge_->FindSharedTreeNodeIdForTab(page);
  ASSERT_TRUE(fresh_id);
  EXPECT_NE(*old_id, *fresh_id);
  EXPECT_FALSE(bridge_->FindTreeNodeIdForTab(page));
  bridge_->RejoinTemporaryTabOnUserActivation(page);
  task_environment()->RunUntilIdle();
  EXPECT_EQ(fresh_id, bridge_->FindSharedTreeNodeIdForTab(page));
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteTombstoneClosesInactiveTemporaryTabsAndProtectsActiveTab) {
  tabs::TabInterface* inactive_a = AddTemporaryTab("https://example.test/a");
  tabs::TabInterface* inactive_b = AddTemporaryTab("https://example.test/b");
  tabs::TabInterface* saved_tab = AddTemporaryTab("https://example.test/saved");
  tabs::TabInterface* active_tab =
      AddTemporaryTab("https://example.test/active");
  ASSERT_TRUE(bridge_->SaveTabAtWorkspaceRoot(browser(), saved_tab));
  task_environment()->RunUntilIdle();

  TabStripModel* model = browser()->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(active_tab));
  ASSERT_EQ(active_tab, model->GetActiveTab());

  const auto id_a = bridge_->FindSharedTreeNodeIdForTab(inactive_a);
  const auto id_b = bridge_->FindSharedTreeNodeIdForTab(inactive_b);
  const auto id_saved = bridge_->FindTreeNodeIdForTab(saved_tab);
  const auto id_active = bridge_->FindSharedTreeNodeIdForTab(active_tab);
  ASSERT_TRUE(id_a.has_value());
  ASSERT_TRUE(id_b.has_value());
  ASSERT_TRUE(id_saved.has_value());
  ASSERT_TRUE(id_active.has_value());

  const auto old_presence_id = bridge_->GetPresenceIdForTab(active_tab);
  const std::string old_stable_key =
      bridge_->GetPresenceStableKeyForTab(active_tab);
  ASSERT_TRUE(old_presence_id.has_value());
  ASSERT_TRUE(base::StartsWith(old_stable_key, "runtime:"));

  FlushPersistence();
  int snapshot_echo_count = 0;
  auto subscription = bridge_->AddTabTreeSnapshotChangedCallback(
      base::BindRepeating(
          [](int* count, const tab_tree::TabTreeSnapshot&) { ++(*count); },
          &snapshot_echo_count));
  // Registration synchronously publishes the current snapshot once.
  ASSERT_EQ(1, snapshot_echo_count);
  snapshot_echo_count = 0;

  ApplyRemoteTombstones({*id_a, *id_b, *id_active}, "receipt-close-temp-1");

  // Inactive temporary tabs closed automatically; active temporary tab and
  // saved tab survived.
  EXPECT_EQ(2, model->count());
  EXPECT_EQ(active_tab, model->GetActiveTab());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(active_tab));
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(saved_tab));

  // Protected active tab has its shared binding invalidated and presence
  // identity rotated so it cannot stall capture or collide on rejoin.
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(active_tab));
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(active_tab).has_value());
  EXPECT_NE(old_presence_id, bridge_->GetPresenceIdForTab(active_tab));
  const std::string new_stable_key =
      bridge_->GetPresenceStableKeyForTab(active_tab);
  EXPECT_NE(old_stable_key, new_stable_key);
  EXPECT_TRUE(base::StartsWith(new_stable_key, "runtime:1:"));

  // Saved tab remained bound and unaffected.
  EXPECT_FALSE(bridge_->IsSharedBindingInvalidatedForTab(saved_tab));
  EXPECT_EQ(id_saved, bridge_->FindTreeNodeIdForTab(saved_tab));

  // Auto-closing must not emit any echo write back to TabTreeStore/sync.
  EXPECT_EQ(0, snapshot_echo_count);
  tab_tree::TabTreeSnapshot exported;
  std::string exported_receipt;
  EXPECT_TRUE(bridge_->ExportTabTreeSyncSnapshot(&exported, &exported_receipt));
  EXPECT_EQ("receipt-close-temp-1", exported_receipt);
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteTombstoneProtectsLastRemainingTemporaryTabInWindow) {
  tabs::TabInterface* only_tab = AddTemporaryTab("https://example.test/only");
  TabStripModel* model = browser()->GetTabStripModel();
  ASSERT_EQ(1, model->count());
  const auto id_only = bridge_->FindSharedTreeNodeIdForTab(only_tab);
  ASSERT_TRUE(id_only.has_value());

  ApplyRemoteTombstones({*id_only}, "receipt-last-tab");

  EXPECT_EQ(1, model->count());
  EXPECT_EQ(only_tab, model->GetTabAtIndex(0));
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(only_tab));
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(only_tab).has_value());
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteTombstoneProtectsSavedPinnedAndFolderParentedTabs) {
  tabs::TabInterface* plain_temp =
      AddTemporaryTab("https://example.test/plain-temp");
  tabs::TabInterface* saved_tab = AddTemporaryTab("https://example.test/saved");
  tabs::TabInterface* pinned_temp =
      AddTemporaryTab("https://example.test/pinned-temp");
  tabs::TabInterface* folder_temp =
      AddTemporaryTab("https://example.test/folder-temp");
  tabs::TabInterface* active_anchor =
      AddTemporaryTab("https://example.test/anchor");

  ASSERT_TRUE(bridge_->SaveTabAtWorkspaceRoot(browser(), saved_tab));
  const auto workspace_id = bridge_->GetActiveWorkspaceForWindow(browser());
  ASSERT_TRUE(workspace_id.has_value());
  tab_tree::TreeNode folder = MakeSavedPage(*workspace_id, GURL());
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.title = u"Work";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(folder));
  const auto id_folder_temp = bridge_->FindSharedTreeNodeIdForTab(folder_temp);
  ASSERT_TRUE(id_folder_temp.has_value());
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->MoveNode(
                *id_folder_temp, *workspace_id, folder.id, "a",
                base::Time::Now()));
  task_environment()->RunUntilIdle();

  TabStripModel* model = browser()->GetTabStripModel();
  model->SetTabPinned(model->GetIndexOfTab(pinned_temp), true);
  ASSERT_TRUE(pinned_temp->IsPinned());
  model->ActivateTabAt(model->GetIndexOfTab(active_anchor));
  ASSERT_EQ(active_anchor, model->GetActiveTab());

  const auto id_plain = bridge_->FindSharedTreeNodeIdForTab(plain_temp);
  const auto id_saved = bridge_->FindTreeNodeIdForTab(saved_tab);
  const auto id_pinned = bridge_->FindSharedTreeNodeIdForTab(pinned_temp);
  ASSERT_TRUE(id_plain.has_value());
  ASSERT_TRUE(id_saved.has_value());
  ASSERT_TRUE(id_pinned.has_value());

  ApplyRemoteTombstones({*id_plain, *id_saved, *id_pinned, *id_folder_temp},
                        "receipt-protected-types");

  // Only the unpinned root temporary tab closes; saved, pinned and
  // folder-parented tabs stay open.
  EXPECT_EQ(4, model->count());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(active_anchor));
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(saved_tab));
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(pinned_temp));
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(folder_temp));
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(saved_tab).has_value());
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(pinned_temp).has_value());
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(folder_temp).has_value());
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteFolderDeletionProtectsFolderParentedTemporaryTab) {
  tabs::TabInterface* folder_temp =
      AddTemporaryTab("https://example.test/folder-temp-deleted-folder");
  tabs::TabInterface* active_anchor =
      AddTemporaryTab("https://example.test/anchor");
  const auto workspace_id = bridge_->GetActiveWorkspaceForWindow(browser());
  ASSERT_TRUE(workspace_id.has_value());
  tab_tree::TreeNode folder = MakeSavedPage(*workspace_id, GURL());
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.title = u"Deleted Folder";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(folder));
  const auto id_folder_temp = bridge_->FindSharedTreeNodeIdForTab(folder_temp);
  ASSERT_TRUE(id_folder_temp.has_value());
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->MoveNode(
                *id_folder_temp, *workspace_id, folder.id, "a",
                base::Time::Now()));
  task_environment()->RunUntilIdle();

  TabStripModel* model = browser()->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(active_anchor));
  ASSERT_EQ(active_anchor, model->GetActiveTab());

  // Simulate ReconcileTabTreeRecords clearing parent_id on a tombstoned child
  // when its parent folder is also tombstoned remotely.
  FlushPersistence();
  tab_tree::TabTreeSnapshot snapshot;
  std::string current_receipt;
  ASSERT_TRUE(bridge_->ExportTabTreeSyncSnapshot(&snapshot, &current_receipt));
  for (tab_tree::TreeNode& node : snapshot.nodes) {
    if (node.id == folder.id || node.id == *id_folder_temp) {
      node.tombstone = true;
      node.parent_id.reset();
      node.modified_at += base::Seconds(5);
    }
  }
  base::RunLoop applied;
  tab_tree::TabTreeStore::Result apply_result =
      tab_tree::TabTreeStore::Result::kDatabaseError;
  bridge_->ApplySyncedTabTreeSnapshotWithReceipt(
      std::move(snapshot), "receipt-deleted-folder",
      base::BindRepeating([] { return true; }),
      base::BindOnce(
          [](base::RunLoop* loop, tab_tree::TabTreeStore::Result* out_result,
             tab_tree::TabTreeStore::Result result) {
            *out_result = result;
            loop->Quit();
          },
          &applied, &apply_result));
  applied.Run();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, apply_result);
  task_environment()->RunUntilIdle();

  // Pre-projection parent_id protects the folder-parented tab from auto-close.
  EXPECT_EQ(2, model->count());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(folder_temp));
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(folder_temp));
  EXPECT_FALSE(bridge_->FindSharedTreeNodeIdForTab(folder_temp).has_value());
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteTombstoneProtectsTabVisibleInActiveSplit) {
  tabs::TabInterface* other_inactive =
      AddTemporaryTab("https://example.test/other");
  tabs::TabInterface* split_right =
      AddTemporaryTab("https://example.test/split-right");
  tabs::TabInterface* split_left =
      AddTemporaryTab("https://example.test/split-left");
  TabStripModel* model = browser()->GetTabStripModel();
  const int left_idx = model->GetIndexOfTab(split_left);
  const int right_idx = model->GetIndexOfTab(split_right);
  model->AddToNewSplit({left_idx, right_idx}, split_tabs::SplitTabVisualData(),
                       split_tabs::SplitTabCreatedSource::kExtensionsApi);
  model->ActivateTabAt(model->GetIndexOfTab(split_left));
  task_environment()->RunUntilIdle();

  ASSERT_EQ(split_left, model->GetActiveTab());
  ASSERT_TRUE(split_left->GetSplit().has_value());
  ASSERT_EQ(split_left->GetSplit(), split_right->GetSplit());

  const auto id_other = bridge_->FindSharedTreeNodeIdForTab(other_inactive);
  const auto id_left = bridge_->FindSharedTreeNodeIdForTab(split_left);
  const auto id_right = bridge_->FindSharedTreeNodeIdForTab(split_right);
  ASSERT_TRUE(id_other.has_value());
  ASSERT_TRUE(id_left.has_value());
  ASSERT_TRUE(id_right.has_value());

  ApplyRemoteTombstones({*id_other, *id_left, *id_right},
                        "receipt-active-split");

  EXPECT_EQ(2, model->count());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(split_left));
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(split_right));
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(split_left));
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(split_right));
}

TEST_F(SessionBridgeRemoteCloseTest,
       RemoteTombstoneRespectsBeforeUnloadVetoWithoutForcingClose) {
  tabs::TabInterface* dirty_temp =
      AddTemporaryTab("https://example.test/dirty-form");
  tabs::TabInterface* active_anchor =
      AddTemporaryTab("https://example.test/anchor");
  TabStripModel* model = browser()->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(active_anchor));
  ASSERT_EQ(active_anchor, model->GetActiveTab());

  SetBeforeUnloadHandler(dirty_temp, true);
  ASSERT_TRUE(dirty_temp->GetContents()->NeedToFireBeforeUnloadOrUnloadEvents());
  const auto id_dirty = bridge_->FindSharedTreeNodeIdForTab(dirty_temp);
  ASSERT_TRUE(id_dirty.has_value());

  ApplyRemoteTombstones({*id_dirty}, "receipt-beforeunload");

  // Pending beforeunload check keeps the tab open rather than force-closing.
  EXPECT_EQ(2, model->count());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(dirty_temp));

  // Answering with veto (as auto_cancel does for an unsaved-form dialog) keeps
  // the tab open silently and leaves its binding invalidated.
  bool fire_unload = true;
  EXPECT_TRUE(session::GroupPageClose::HandleBeforeUnloadFired(
      dirty_temp->GetContents(), /*proceed=*/false, &fire_unload));
  EXPECT_FALSE(fire_unload);
  task_environment()->RunUntilIdle();

  EXPECT_EQ(2, model->count());
  EXPECT_NE(TabStripModel::kNoTab, model->GetIndexOfTab(dirty_temp));
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(dirty_temp));

  // Disarm simulated handler so TearDown closes the remaining tab directly.
  SetBeforeUnloadHandler(dirty_temp, false);
}

TEST_F(SessionBridgeRemoteCloseTest,
       LocalDeleteAndUndoNeverAutoCloseAndSingleClosePropagatesTombstone) {
  tabs::TabInterface* temp_a = AddTemporaryTab("https://example.test/local-a");
  tabs::TabInterface* temp_b = AddTemporaryTab("https://example.test/local-b");
  TabStripModel* model = browser()->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(temp_b));
  const auto id_a = bridge_->FindSharedTreeNodeIdForTab(temp_a);
  ASSERT_TRUE(id_a.has_value());

  // Local TabTreeStore delete + undo never triggers remote-tombstone close.
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->DeleteNode(*id_a, base::Time::Now()));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(2, model->count());
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->UndoLastMutation());
  task_environment()->RunUntilIdle();
  EXPECT_EQ(2, model->count());

  // Single user close of a local temporary tab tombstones its shared TreeNode.
  tabs::TabInterface* temp_c = AddTemporaryTab("https://example.test/close-c");
  const auto id_c = bridge_->FindSharedTreeNodeIdForTab(temp_c);
  ASSERT_TRUE(id_c.has_value());
  model->CloseWebContentsAt(model->GetIndexOfTab(temp_c),
                            TabCloseTypes::CLOSE_USER_GESTURE);
  task_environment()->RunUntilIdle();

  tab_tree::TreeNode closed_node;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->GetNode(*id_c, &closed_node));
  EXPECT_TRUE(closed_node.tombstone);
  EXPECT_TRUE(closed_node.is_temporary);
}

TEST_F(SessionBridgeRemoteCloseTest,
       ProtectedTabRejoinsSyncOnNavigationAndRacedActivationProtectsTab) {
  tabs::TabInterface* raced_tab = AddTemporaryTab("https://example.test/raced");
  tabs::TabInterface* protected_tab =
      AddTemporaryTab("https://example.test/protected");
  TabStripModel* model = browser()->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(protected_tab));

  const auto id_raced = bridge_->FindSharedTreeNodeIdForTab(raced_tab);
  const auto id_protected = bridge_->FindSharedTreeNodeIdForTab(protected_tab);
  ASSERT_TRUE(id_raced.has_value());
  ASSERT_TRUE(id_protected.has_value());

  // Activate `raced_tab` after the synced tombstone commits but before the
  // deferred close task executes; re-checking active state must protect it.
  ApplyRemoteTombstones(
      {*id_raced, *id_protected}, "receipt-raced-and-rejoin",
      base::BindOnce(
          [](TabStripModel* tab_model, tabs::TabInterface* tab) {
            const int idx = tab_model->GetIndexOfTab(tab);
            ASSERT_NE(TabStripModel::kNoTab, idx);
            tab_model->ActivateTabAt(idx);
          },
          model, raced_tab));

  // `raced_tab` became active before the posted close ran (protected), while
  // `protected_tab` was no longer active and therefore closed.
  EXPECT_EQ(1, model->count());
  ASSERT_EQ(raced_tab, model->GetActiveTab());
  EXPECT_TRUE(bridge_->IsSharedBindingInvalidatedForTab(raced_tab));

  // Navigating the protected tab clears invalidation and binds a fresh shared
  // temporary TreeNode while keeping its rotated presence stable key.
  const std::string rotated_key =
      bridge_->GetPresenceStableKeyForTab(raced_tab);
  EXPECT_TRUE(base::StartsWith(rotated_key, "runtime:1:"));
  // AddTab uses the real browser navigator, not a TestWebContents.
  NavigateAndCommit(raced_tab->GetContents(),
                    GURL("https://example.test/rejoined"));
  task_environment()->RunUntilIdle();

  EXPECT_FALSE(bridge_->IsSharedBindingInvalidatedForTab(raced_tab));
  const auto new_id = bridge_->FindSharedTreeNodeIdForTab(raced_tab);
  ASSERT_TRUE(new_id.has_value());
  EXPECT_NE(*id_raced, *new_id);
  EXPECT_EQ(rotated_key, bridge_->GetPresenceStableKeyForTab(raced_tab));
}

}  // namespace
}  // namespace ahoi
