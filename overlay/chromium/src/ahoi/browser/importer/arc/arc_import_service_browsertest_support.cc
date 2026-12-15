// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_service_browsertest_support.h"

namespace ahoi::importer::arc::test {

std::string SidebarFixture(const GURL& first, const GURL& second) {
  // Same schema-1 serialized-map/root/split representation exercised by the
  // parser fixtures, reduced to one workspace and one two-member split.
  return base::StringPrintf(R"json({
    "version":1,
    "sidebar":{"containers":[{"global":{}},{
      "spaces":["space-a",{
        "id":"space-a","title":"Imported workspace",
        "newContainerIDs":[{"pinned":{}},"root-pinned",
          {"unpinned":{"_0":{"shared":{}}}},"root-unpinned"]
      }],
      "items":[
        "root-pinned",{"id":"root-pinned","parentID":null,
          "childrenIds":[],"title":null,
          "data":{"itemContainer":{"containerType":{
            "spaceItems":{"_0":"space-a"}}}}},
        "root-unpinned",{"id":"root-unpinned","parentID":null,
          "childrenIds":["split-a"],"title":null,
          "data":{"itemContainer":{"containerType":{
            "spaceItems":{"_0":"space-a"}}}}},
        "split-a",{"id":"split-a","parentID":"root-unpinned",
          "childrenIds":["first","second"],"title":"Imported split",
          "data":{"splitView":{"layoutOrientation":"horizontal",
            "focusItemID":"second",
            "itemWidthFactors":["first",0.4,"second",0.6]}}},
        "first",{"id":"first","parentID":"split-a",
          "childrenIds":[],"title":"Imported first",
          "data":{"tab":{"savedTitle":"Imported first","savedURL":"%s"}}},
        "second",{"id":"second","parentID":"split-a",
          "childrenIds":[],"title":"Imported second",
          "data":{"tab":{"savedTitle":"Imported second","savedURL":"%s"}}}
      ]
    }]}
  })json",
                            first.spec().c_str(), second.spec().c_str());
}

ArcImportSelection ConfirmedSelection() {
  return {.import_sidebar = true,
          .reconstruct_splits = true,
          .backup_confirmed = true,
          .commit_confirmed = true,
          .selected_browser_profiles = {"Default"}};
}

ArcImportServiceBrowserTest::ArcImportServiceBrowserTest() = default;

ArcImportServiceBrowserTest::~ArcImportServiceBrowserTest() = default;

void ArcImportServiceBrowserTest::SetUpOnMainThread() {
  InProcessBrowserTest::SetUpOnMainThread();
  base::ScopedAllowBlockingForTesting allow_blocking;
  if (IsArcApplicationRunning()) {
    GTEST_SKIP() << "Real Arc is running; production source-use gate retained";
  }
  ASSERT_TRUE(source_directory_.CreateUniqueTempDir());
  const base::FilePath arc_profile = source_directory_.GetPath()
                                         .AppendASCII("Arc")
                                         .AppendASCII("User Data")
                                         .AppendASCII("Default");
  ASSERT_TRUE(base::CreateDirectory(arc_profile));
  ASSERT_TRUE(base::SetPosixFilePermissions(arc_profile, 0700));
  ASSERT_TRUE(base::WriteFile(arc_profile.AppendASCII("Preferences"), "{}"));
  first_response_ =
      std::make_unique<net::test_server::ControllableHttpResponse>(
          embedded_test_server(), "/arc/first");
  second_response_ =
      std::make_unique<net::test_server::ControllableHttpResponse>(
          embedded_test_server(), "/arc/second");
  ASSERT_TRUE(embedded_test_server()->Start());
  sidebar_json_ = SidebarFixture(embedded_test_server()->GetURL("/arc/first"),
                                 embedded_test_server()->GetURL("/arc/second"));
  ASSERT_TRUE(base::WriteFile(SidebarPath(), sidebar_json_));
  ASSERT_TRUE(base::SetPosixFilePermissions(SidebarPath(), 0600));

  ASSERT_TRUE(
      BrowserView::GetBrowserViewForBrowser(browser())->IsAhoiBrowserSurface());
  bridge_ = SessionBridgeFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(bridge_);
  ASSERT_TRUE(bridge_->is_operational());
  base::RunLoop ready;
  bridge_->RunWhenReadyForTesting(ready.QuitClosure());
  ready.Run();
  ASSERT_TRUE(bridge_->is_ready());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://settings/importData")));

  const auto workspace_id = bridge_->GetActiveWorkspaceForWindow(browser());
  ASSERT_TRUE(workspace_id);
  const auto now = base::Time::UnixEpoch() + base::Seconds(10);
  tab_tree::TreeNode folder{
      .id = base::Uuid::ParseLowercase("eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee"),
      .workspace_id = *workspace_id,
      .type = tab_tree::TreeNodeType::kFolder,
      .title = u"Existing folder",
      .icon = u"code",
      .sort_key = "z-folder",
      .created_at = now,
      .modified_at = now,
  };
  tab_tree::TreeNode child{
      .id = base::Uuid::ParseLowercase("00000000-0000-4000-8000-000000000001"),
      .workspace_id = *workspace_id,
      .parent_id = folder.id,
      .type = tab_tree::TreeNodeType::kSavedPage,
      .title = u"Before rename",
      .url = GURL("https://local-saved.example.test/"),
      .sort_key = "a-child",
      .created_at = now,
      .modified_at = now,
  };
  ASSERT_EQ(Store::Result::kOk, bridge_->tab_tree_store()->CreateNode(folder));
  ASSERT_EQ(Store::Result::kOk, bridge_->tab_tree_store()->CreateNode(child));
  ASSERT_EQ(Store::Result::kOk,
            bridge_->tab_tree_store()->RenameNode(
                child.id, u"Existing renamed child", now + base::Seconds(1)));
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&previous_tree_));
  ASSERT_FALSE(previous_tree_.undo_operations.empty());
  base::test::TestFuture<bool> flushed;
  bridge_->FlushPersistenceForBackup(flushed.GetCallback());
  ASSERT_TRUE(flushed.Get());

  service_ =
      std::make_unique<ArcImportService>(browser()->GetProfile(), bridge_);
  ASSERT_EQ(ArcImportStatus::kOk,
            ArcImportServiceTestPeer::SeedFromFiles(
                service_.get(), source_directory_.GetPath(), &plan_, &token_));
  ASSERT_EQ(1u, plan_.splits.size());
  ASSERT_EQ(2u, plan_.splits.front().member_node_ids.size());
  ASSERT_EQ(1u, plan_.tree.workspaces.size());
  initial_tab_count_ = browser()->GetTabStripModel()->count();
}

void ArcImportServiceBrowserTest::TearDownOnMainThread() {
  if (service_) {
    service_->Shutdown();
    service_.reset();
  }
  first_response_.reset();
  second_response_.reset();
  bridge_ = nullptr;
  InProcessBrowserTest::TearDownOnMainThread();
}

}  // namespace ahoi::importer::arc::test
