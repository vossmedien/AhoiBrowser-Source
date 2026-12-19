// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "base/files/file_util.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/test_browser_window.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {
using test_support::MakeSavedPage;
using test_support::SessionBridgeTest;
// #117 K6: closing the only window of a Workspace closes all of its tabs at
// once (Browser::OnWindowClosing -> TabStripModel::CloseAllTabs) and then the
// window. The Workspace, its saved pages and folder survive into the next
// start.
TEST_F(SessionBridgeTest, ClosingTheOnlyWindowKeepsSavedTabsAfterRestart) {
  // Created as the user does, so the store knows the Workspace and accepts
  // its saved pages.
  const std::vector<tab_tree::Workspace> existing =
      workspace_service_->ordered_workspaces();
  ASSERT_FALSE(existing.empty());
  const base::Uuid primary_id = existing.front().id;
  const std::optional<base::Uuid> solo_id =
      bridge_->CreateWorkspace(u"Solo", u"S", std::nullopt);
  ASSERT_TRUE(solo_id.has_value());
  task_environment()->RunUntilIdle();
  BrowserWindowCreateParams params(profile(), /*from_user_gesture=*/true);
  std::unique_ptr<BrowserWindowInterface> solo_window =
      CreateBrowserWithTestWindowForParams(std::move(params));
  ASSERT_TRUE(solo_window);
  ASSERT_TRUE(bridge_->SetActiveWorkspaceForWindow(
      solo_window.get(), *solo_id, WorkspaceActivationSource::kKeyboard));
  ASSERT_TRUE(bridge_->SetActiveWorkspaceForWindow(
      browser(), primary_id, WorkspaceActivationSource::kKeyboard));
  const base::Uuid workspace_id = *solo_id;

  tab_tree::TreeNode folder =
      MakeSavedPage(workspace_id, GURL("https://example.test/folder"));
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.title = u"Project";
  folder.url = GURL();
  folder.sort_key = "a";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(folder));
  std::vector<tab_tree::TreeNode> pages;
  for (const char* path : {"open-root", "open-nested", "closed-nested"}) {
    tab_tree::TreeNode page = MakeSavedPage(
        workspace_id, GURL(std::string("https://example.test/") + path));
    page.sort_key = path;
    if (std::string_view(path) != "open-root") {
      page.parent_id = folder.id;
    }
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
              bridge_->tab_tree_store()->CreateNode(page));
    pages.push_back(page);
  }

  // Two saved pages are open in tabs, one stays closed, and a temporary tab
  // shares the window.
  TabStripModel* model = solo_window->GetTabStripModel();
  for (size_t i = 0; i < 2; ++i) {
    AddTab(solo_window.get(), pages[i].url);
    task_environment()->RunUntilIdle();
    ASSERT_EQ(bridge_->GetWorkspaceForTab(model->GetActiveTab()), workspace_id);
    ASSERT_TRUE(bridge_->BindTreeNodeToTab(pages[i], model->GetActiveTab()));
  }
  AddTab(solo_window.get(), GURL("https://example.test/temporary"));
  task_environment()->RunUntilIdle();

  model->CloseAllTabs();
  task_environment()->RunUntilIdle();
  ASSERT_EQ(0, model->count());
  solo_window.reset();
  task_environment()->RunUntilIdle();
  ASSERT_EQ(1u, bridge_->tracked_window_count());

  const base::FilePath database_path =
      profile()->GetPath().AppendASCII(kTabTreeDatabaseFilename);
  FlushPersistence();
  bridge_->Shutdown();
  // Drain BLOCK_SHUTDOWN WAL persistence posted by Shutdown() before reopen.
  task_environment()->RunUntilIdle();

  tab_tree::TabTreeStore reopened_store;
  ASSERT_TRUE(reopened_store.Initialize(database_path));
  std::vector<tab_tree::Workspace> reopened_workspaces;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            reopened_store.GetWorkspaces(&reopened_workspaces));
  EXPECT_TRUE(std::ranges::any_of(
      reopened_workspaces,
      [&](const tab_tree::Workspace& w) { return w.id == workspace_id; }));
  tab_tree::TreeNode persisted;
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            reopened_store.GetNode(folder.id, &persisted));
  EXPECT_EQ(folder, persisted);
  for (const tab_tree::TreeNode& page : pages) {
    SCOPED_TRACE(page.url.spec());
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
              reopened_store.GetNode(page.id, &persisted));
    EXPECT_EQ(page.url, persisted.url);
    EXPECT_EQ(page.parent_id, persisted.parent_id);
    EXPECT_FALSE(persisted.is_temporary);
    EXPECT_FALSE(persisted.tombstone);
    EXPECT_FALSE(reopened_store.IsNodeArchived(page.id));
  }
}
}  // namespace
}  // namespace ahoi
