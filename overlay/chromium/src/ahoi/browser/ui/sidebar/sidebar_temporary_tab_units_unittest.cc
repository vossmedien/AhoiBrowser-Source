// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_units.h"

#include <optional>
#include <set>
#include <vector>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/uuid.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

class SidebarTemporaryTabUnitsTest : public test_support::SessionBridgeTest {
 protected:
  tabs::TabInterface* AddBoundPage(const char* url) {
    AddTab(browser(), GURL(url));
    tabs::TabInterface* tab = browser()->GetTabStripModel()->GetActiveTab();
    task_environment()->RunUntilIdle();
    return tab;
  }

  base::Uuid ActiveWorkspace() const {
    return *bridge_->GetActiveWorkspaceForWindow(browser());
  }
};

TEST_F(SidebarTemporaryTabUnitsTest,
       TracksUnboundAndBoundTabsImmediatelyFromTabStrip) {
  tabs::TabInterface* bound = AddBoundPage("https://example.test/bound");
  ASSERT_TRUE(bound);
  const std::optional<base::Uuid> bound_id =
      bridge_->FindSharedTreeNodeIdForTab(bound);
  ASSERT_TRUE(bound_id.has_value());

  // AddTab inserts at index 0; do not pump the posted EnsureTreeNodeForTab task
  // yet so the new tab is live in TabStripModel without a durable node ID.
  AddTab(browser(), GURL("https://example.test/unbound"));
  tabs::TabInterface* unbound = browser()->GetTabStripModel()->GetTabAtIndex(0);
  ASSERT_TRUE(unbound);
  ASSERT_FALSE(bridge_->FindSharedTreeNodeIdForTab(unbound).has_value());

  const std::vector<LiveTemporaryRowUnit> units =
      CollectLiveTemporaryRowUnitsFromTabStrip(browser()->GetTabStripModel(),
                                               bridge_, browser(), {},
                                               ActiveWorkspace());
  ASSERT_EQ(2u, units.size());
  EXPECT_EQ(0, units[0].first_tab_strip_index);
  EXPECT_EQ(0, units[0].last_tab_strip_index);
  ASSERT_EQ(1u, units[0].members.size());
  EXPECT_FALSE(units[0].members[0].node_id.has_value());
  EXPECT_EQ(unbound->GetHandle().raw_value(),
            units[0].members[0].runtime_handle);

  EXPECT_EQ(1, units[1].first_tab_strip_index);
  EXPECT_EQ(1, units[1].last_tab_strip_index);
  ASSERT_EQ(1u, units[1].members.size());
  EXPECT_EQ(*bound_id, units[1].members[0].node_id);
  EXPECT_EQ(bound->GetHandle().raw_value(), units[1].members[0].runtime_handle);

  // Clicking a remote tab above the unbound tab must insert at index 0, never
  // below the unbound tab at index 1.
  const base::Uuid remote_above = base::Uuid::GenerateRandomV4();
  const std::vector<TemporaryRowOrderEntry> previous_order = {
      TemporaryRowOrderEntry::FromNodeId(remote_above),
      units[0].members[0],
      units[1].members[0],
  };
  EXPECT_EQ(0, ComputeRemoteTabInsertIndex(previous_order, units, remote_above,
                                           /*fallback=*/0));
}

TEST_F(SidebarTemporaryTabUnitsTest,
       ExpandsMixedSplitAndNativeTabGroupFullSpans) {
  tabs::TabInterface* temp_split_pane =
      AddBoundPage("https://example.test/split-temp");
  tabs::TabInterface* saved_split_pane =
      AddBoundPage("https://example.test/split-saved");
  ASSERT_TRUE(bridge_->SaveTabAtWorkspaceRoot(browser(), saved_split_pane));
  task_environment()->RunUntilIdle();

  TabStripModel* const model = browser()->GetTabStripModel();
  // AddTab prepends, so saved_split_pane is index 0 and temp_split_pane is 1.
  ASSERT_EQ(0, model->GetIndexOfTab(saved_split_pane));
  ASSERT_EQ(1, model->GetIndexOfTab(temp_split_pane));
  model->AddToNewSplit({0, 1}, split_tabs::SplitTabVisualData(),
                       split_tabs::SplitTabCreatedSource::kExtensionsApi);
  task_environment()->RunUntilIdle();

  const std::vector<LiveTemporaryRowUnit> split_units =
      CollectLiveTemporaryRowUnitsFromTabStrip(model, bridge_, browser(), {},
                                               ActiveWorkspace());
  ASSERT_EQ(1u, split_units.size());
  EXPECT_EQ(0, split_units[0].first_tab_strip_index);
  EXPECT_EQ(1, split_units[0].last_tab_strip_index);

  // Now add a native TabGroup [saved_group_tab(0), temp_group_tab(1)] where the
  // saved member is hidden in tree_parented_tabs. The collected unit must still
  // span [0, 1] so inserting before it yields 0 rather than 1 inside the group.
  tabs::TabInterface* temp_group_tab =
      AddBoundPage("https://example.test/group-temp");
  tabs::TabInterface* saved_group_tab =
      AddBoundPage("https://example.test/group-saved");
  ASSERT_TRUE(bridge_->SaveTabAtWorkspaceRoot(browser(), saved_group_tab));
  task_environment()->RunUntilIdle();
  ASSERT_EQ(0, model->GetIndexOfTab(saved_group_tab));
  ASSERT_EQ(1, model->GetIndexOfTab(temp_group_tab));
  const auto group_id = model->AddToNewGroup({0, 1});
  model->ChangeTabGroupVisuals(
      group_id, tab_groups::TabGroupVisualData(
                    u"Group", tab_groups::TabGroupColorId::kBlue));
  task_environment()->RunUntilIdle();

  const std::vector<LiveTemporaryRowUnit> units =
      CollectLiveTemporaryRowUnitsFromTabStrip(
          model, bridge_, browser(), {saved_group_tab}, ActiveWorkspace());
  ASSERT_EQ(2u, units.size());
  EXPECT_EQ(0, units[0].first_tab_strip_index);
  EXPECT_EQ(1, units[0].last_tab_strip_index);
  EXPECT_EQ(2, units[1].first_tab_strip_index);
  EXPECT_EQ(3, units[1].last_tab_strip_index);
}

TEST_F(SidebarTemporaryTabUnitsTest,
       ExcludesTreeParentedTemporaryTabsAndMarksPinnedUnits) {
  tabs::TabInterface* normal = AddBoundPage("https://example.test/normal");
  tabs::TabInterface* parented = AddBoundPage("https://example.test/parented");
  tabs::TabInterface* pinned = AddBoundPage("https://example.test/pinned");

  TabStripModel* const model = browser()->GetTabStripModel();
  model->SetTabPinned(model->GetIndexOfTab(pinned), true);
  ASSERT_EQ(0, model->GetIndexOfTab(pinned));
  ASSERT_EQ(1, model->IndexOfFirstNonPinnedTab());

  const std::vector<LiveTemporaryRowUnit> units =
      CollectLiveTemporaryRowUnitsFromTabStrip(
          model, bridge_, browser(), {parented}, ActiveWorkspace());
  ASSERT_EQ(2u, units.size());
  EXPECT_TRUE(units[0].pinned);
  EXPECT_EQ(0, units[0].first_tab_strip_index);
  EXPECT_EQ(0, units[0].last_tab_strip_index);

  EXPECT_FALSE(units[1].pinned);
  EXPECT_EQ(model->GetIndexOfTab(normal), units[1].first_tab_strip_index);
  EXPECT_EQ(model->GetIndexOfTab(normal), units[1].last_tab_strip_index);
}

TEST_F(SidebarTemporaryTabUnitsTest,
       BackToBackRemoteOpenSeesNewlyInsertedTabBeforeUiRefresh) {
  const base::Uuid workspace_id = ActiveWorkspace();
  tab_tree::TreeNode r1 =
      test_support::MakeSavedPage(workspace_id, GURL("https://example.test/r1"));
  r1.is_temporary = true;
  tab_tree::TreeNode r2 =
      test_support::MakeSavedPage(workspace_id, GURL("https://example.test/r2"));
  r2.is_temporary = true;
  r2.sort_key = "b";
  tab_tree::TreeNode r3 =
      test_support::MakeSavedPage(workspace_id, GURL("https://example.test/r3"));
  r3.is_temporary = true;
  r3.sort_key = "c";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateTemporaryPage(r1));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateTemporaryPage(r2));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateTemporaryPage(r3));

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      TemporaryRowOrderEntry::FromNodeId(r1.id),
      TemporaryRowOrderEntry::FromNodeId(r2.id),
      TemporaryRowOrderEntry::FromNodeId(r3.id),
  };

  // Open r1 synchronously without pumping posted sidebar refresh tasks.
  AddTab(browser(), r1.url);
  TabStripModel* const model = browser()->GetTabStripModel();
  tabs::TabInterface* const opened_r1 = model->GetTabAtIndex(0);
  ASSERT_TRUE(opened_r1);
  ASSERT_TRUE(bridge_->BindTreeNodeToTab(r1, opened_r1));

  // Immediately opening r3 reads live TabStripModel state (never stale sidebar
  // views), so r3 inserts at index 1 (after r1) instead of index 0 (above r1).
  const std::vector<LiveTemporaryRowUnit> live_units =
      CollectLiveTemporaryRowUnitsFromTabStrip(model, bridge_, browser(), {},
                                               workspace_id);
  ASSERT_EQ(1u, live_units.size());
  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(previous_order, live_units, r3.id,
                                           /*fallback=*/0,
                                           model->IndexOfFirstNonPinnedTab()));
}

}  // namespace
}  // namespace ahoi::sidebar
