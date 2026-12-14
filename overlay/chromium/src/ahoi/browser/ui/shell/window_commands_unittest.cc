// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// "Alle Fenster zusammenführen" through the real command, Chromium's window
// move and Ahoi's session bridge (issue #81 criteria 2 and 4).

#include "ahoi/browser/ui/shell/window_commands.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/test_browser_window.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

using test_support::MakeSavedPage;

// Everything the merge must leave unchanged for one row.
struct RowIdentity {
  raw_ptr<tabs::TabInterface> tab;
  raw_ptr<content::WebContents> contents;
  raw_ptr<content::StoragePartition> partition;
  std::optional<base::Uuid> workspace_id;
  std::optional<base::Uuid> node_id;
  std::optional<split_tabs::SplitTabId> split;
};

class WindowCommandsMergeTest : public test_support::SessionBridgeTest {
 protected:
  void TearDown() override {
    base::RunLoop().RunUntilIdle();
    // TestBrowserWindow has no BrowserView to run the production close
    // sequence; empty every auxiliary window before its owner goes away.
    for (std::unique_ptr<BrowserWindowInterface>& extra : extra_browsers_) {
      extra->GetTabStripModel()->CloseAllTabs();
      extra.reset();
    }
    test_support::SessionBridgeTest::TearDown();
  }

  BrowserWindowInterface* CreateWindow(Profile* profile) {
    extra_browsers_.push_back(CreateBrowserWithTestWindowForParams(
        BrowserWindowCreateParams(BrowserWindowInterface::Type::TYPE_NORMAL,
                                  *profile, /*from_user_gesture=*/true)));
    return extra_browsers_.back().get();
  }

  RowIdentity Capture(tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    return {
        .tab = tab,
        .contents = contents,
        .partition = contents->GetPrimaryMainFrame()->GetStoragePartition(),
        .workspace_id = bridge_->GetWorkspaceForTab(tab),
        .node_id = bridge_->FindTreeNodeIdForTab(tab),
        .split = tab->GetSplit(),
    };
  }

  void ExpectUnchanged(const RowIdentity& before) {
    SCOPED_TRACE(before.contents->GetVisibleURL().spec());
    EXPECT_EQ(before.contents.get(), before.tab->GetContents());
    EXPECT_EQ(before.partition.get(), before.tab->GetContents()
                                          ->GetPrimaryMainFrame()
                                          ->GetStoragePartition());
    EXPECT_EQ(before.workspace_id, bridge_->GetWorkspaceForTab(before.tab));
    EXPECT_EQ(before.node_id, bridge_->FindTreeNodeIdForTab(before.tab));
    EXPECT_EQ(before.split, before.tab->GetSplit());
  }

  std::vector<std::unique_ptr<BrowserWindowInterface>> extra_browsers_;
};

// Criterion 2: Workspace, folder and split of every row stay as they were.
TEST_F(WindowCommandsMergeTest, KeepsWorkspaceFolderAndSplitOfEveryRow) {
  // Through the bridge, so the tree store knows both Workspaces and accepts
  // the folder below (a service-only Workspace has no store row).
  const std::optional<base::Uuid> harbour_id =
      bridge_->CreateWorkspace(u"Hafen", u"H", std::nullopt);
  const std::optional<base::Uuid> galley_id =
      bridge_->CreateWorkspace(u"Kombüse", u"K", std::nullopt);
  ASSERT_TRUE(harbour_id.has_value());
  ASSERT_TRUE(galley_id.has_value());
  task_environment()->RunUntilIdle();

  // Target window: one page of "Hafen".
  ASSERT_TRUE(bridge_->SetActiveWorkspaceForWindow(
      browser(), *harbour_id, WorkspaceActivationSource::kKeyboard));
  AddTab(browser(), GURL("https://example.test/mole"));
  task_environment()->RunUntilIdle();
  tabs::TabInterface* const target_tab =
      browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(target_tab);

  // Second window shows "Kombüse": a saved page inside a folder and a split.
  BrowserWindowInterface* const second = CreateWindow(profile());
  ASSERT_TRUE(second);
  ASSERT_TRUE(bridge_->SetActiveWorkspaceForWindow(
      second, *galley_id, WorkspaceActivationSource::kKeyboard));
  const GURL foldered_url("https://example.test/logbuch");
  AddTab(second, foldered_url);
  AddTab(second, GURL("https://example.test/links"));
  AddTab(second, GURL("https://example.test/rechts"));
  task_environment()->RunUntilIdle();
  TabStripModel* const second_model = second->GetTabStripModel();
  ASSERT_EQ(3, second_model->count());

  tab_tree::TreeNode folder = MakeSavedPage(*galley_id, GURL());
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.title = u"Vorräte";
  folder.sort_key = "folder-a";
  tab_tree::TreeNode page = MakeSavedPage(*galley_id, foldered_url);
  page.parent_id = folder.id;
  page.sort_key = "nested-a";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(page));
  // AddTab inserts at index 0, so the first page added is the last one.
  tabs::TabInterface* const foldered = second_model->GetTabAtIndex(2);
  ASSERT_TRUE(bridge_->BindTreeNodeToTab(page, foldered));

  const split_tabs::SplitTabId split = second_model->AddToNewSplit(
      {0, 1}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kExtensionsApi);
  task_environment()->RunUntilIdle();
  tabs::TabInterface* const split_left = second_model->GetTabAtIndex(0);
  tabs::TabInterface* const split_right = second_model->GetTabAtIndex(1);
  ASSERT_EQ(split, split_left->GetSplit());
  ASSERT_EQ(split, split_right->GetSplit());

  const RowIdentity rows[] = {Capture(target_tab), Capture(foldered),
                              Capture(split_left), Capture(split_right)};
  ASSERT_EQ(*harbour_id, rows[0].workspace_id);
  for (const RowIdentity& row : {rows[1], rows[2], rows[3]}) {
    ASSERT_EQ(*galley_id, row.workspace_id);
  }
  ASSERT_EQ(page.id, rows[1].node_id);

  ASSERT_TRUE(window_commands::CanMergeAllWindows(browser()));
  EXPECT_EQ(1u, window_commands::MergeAllWindows(browser()));
  task_environment()->RunUntilIdle();

  TabStripModel* const target_model = browser()->GetTabStripModel();
  EXPECT_EQ(4, target_model->count());
  EXPECT_EQ(0, second_model->count());
  EXPECT_TRUE(static_cast<TestBrowserWindow*>(second->GetWindow())->IsClosed());
  for (const RowIdentity& row : rows) {
    EXPECT_NE(TabStripModel::kNoTab, target_model->GetIndexOfTab(row.tab));
    EXPECT_EQ(target_model, bridge_->FindTabStripModelForTab(row.tab));
    ExpectUnchanged(row);
  }
  // The folder row is still the same saved page inside the same folder.
  tab_tree::TreeNode stored;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->GetNode(page.id, &stored));
  EXPECT_EQ(folder.id, stored.parent_id);
  EXPECT_EQ(*galley_id, stored.workspace_id);
  // Both halves of the split still form the one split, side by side.
  EXPECT_EQ(1, target_model->GetIndexOfTab(split_right) -
                   target_model->GetIndexOfTab(split_left));
  // The target keeps its own page and Workspace in front.
  EXPECT_EQ(target_tab, target_model->GetActiveTab());
  EXPECT_EQ(*harbour_id, bridge_->GetActiveWorkspaceForWindow(browser()));
}

// Criterion 4: a fully separated Workspace (its own Profile) and an incognito
// window never take part, so no website session crosses a Profile boundary.
TEST_F(WindowCommandsMergeTest, NeverMixesSeparatedOrIncognitoSessions) {
  AddTab(browser(), GURL("https://example.test/eigen"));
  Profile* const separated =
      profile_manager()->CreateTestingProfile("separated-workspace");
  ASSERT_TRUE(separated);
  Profile* const incognito =
      profile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  ASSERT_TRUE(incognito);

  BrowserWindowInterface* const separated_window = CreateWindow(separated);
  BrowserWindowInterface* const incognito_window = CreateWindow(incognito);
  AddTab(separated_window, GURL("https://example.test/getrennt"));
  AddTab(incognito_window, GURL("https://example.test/privat"));
  task_environment()->RunUntilIdle();
  content::WebContents* const separated_contents =
      separated_window->GetTabStripModel()->GetWebContentsAt(0);
  content::WebContents* const incognito_contents =
      incognito_window->GetTabStripModel()->GetWebContentsAt(0);

  // Nothing of this Profile to merge: the command stays unavailable.
  EXPECT_FALSE(window_commands::CanMergeAllWindows(browser()));
  EXPECT_EQ(0u, window_commands::MergeAllWindows(browser()));

  // A second window of the same Profile is merged; the others still are not.
  BrowserWindowInterface* const same_profile = CreateWindow(profile());
  AddTab(same_profile, GURL("https://example.test/zweites"));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(1u, window_commands::MergeAllWindows(browser()));

  EXPECT_EQ(2, browser()->GetTabStripModel()->count());
  for (int i = 0; i < browser()->GetTabStripModel()->count(); ++i) {
    EXPECT_EQ(profile(), browser()
                             ->GetTabStripModel()
                             ->GetWebContentsAt(i)
                             ->GetBrowserContext());
  }
  ASSERT_EQ(1, separated_window->GetTabStripModel()->count());
  EXPECT_EQ(separated_contents,
            separated_window->GetTabStripModel()->GetWebContentsAt(0));
  EXPECT_EQ(separated, separated_contents->GetBrowserContext());
  ASSERT_EQ(1, incognito_window->GetTabStripModel()->count());
  EXPECT_EQ(incognito_contents,
            incognito_window->GetTabStripModel()->GetWebContentsAt(0));
  EXPECT_EQ(incognito, incognito_contents->GetBrowserContext());
  EXPECT_FALSE(static_cast<TestBrowserWindow*>(separated_window->GetWindow())
                   ->IsClosed());
  EXPECT_FALSE(static_cast<TestBrowserWindow*>(incognito_window->GetWindow())
                   ->IsClosed());
}

}  // namespace
}  // namespace ahoi
