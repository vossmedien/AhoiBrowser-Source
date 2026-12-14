// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge_unittest_support.h"

#include <string>
#include <utility>

#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/run_loop.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/test_browser_window.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::test_support {

tab_tree::Workspace MakeWorkspace(std::u16string name, std::string sort_key) {
  const base::Time now = base::Time::Now();
  tab_tree::Workspace workspace;
  workspace.id = base::Uuid::GenerateRandomV4();
  workspace.name = std::move(name);
  workspace.sort_key = std::move(sort_key);
  workspace.created_at = now;
  workspace.modified_at = now;
  return workspace;
}

tab_tree::TreeNode MakeSavedPage(const base::Uuid& workspace_id,
                                 const GURL& url) {
  const base::Time now = base::Time::Now();
  tab_tree::TreeNode node;
  node.id = base::Uuid::GenerateRandomV4();
  node.workspace_id = workspace_id;
  node.type = tab_tree::TreeNodeType::kSavedPage;
  node.title = u"Production";
  node.url = url;
  node.sort_key = "a";
  node.created_at = now;
  node.modified_at = now;
  return node;
}

AhoiBrowserWindowTest::AhoiBrowserWindowTest() = default;

AhoiBrowserWindowTest::~AhoiBrowserWindowTest() = default;

void AhoiBrowserWindowTest::SetUp() {
  BrowserWithTestWindowTest::SetUp();
  browser_ = CreateBrowserWithTestWindowForParams(BrowserWindowCreateParams(
      BrowserWindowInterface::Type::TYPE_NORMAL, *profile(),
      /*from_user_gesture=*/true));
  ASSERT_TRUE(browser_);
}

void AhoiBrowserWindowTest::TearDown() {
  // As the upstream fixture did before M157: let posted work settle, then
  // empty the window before its Browser is destroyed ahead of the profile.
  base::RunLoop().RunUntilIdle();
  if (browser_) {
    browser_->GetTabStripModel()->CloseAllTabs();
  }
  browser_.reset();
  BrowserWithTestWindowTest::TearDown();
}

void AhoiBrowserWindowTest::AddTab(BrowserWindowInterface* browser,
                                   const GURL& url) {
  NavigateParams params(browser, url, ui::PAGE_TRANSITION_TYPED);
  params.tabstrip_index = 0;
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  ::Navigate(&params);
  ASSERT_TRUE(params.navigated_or_inserted_contents);
  CommitPendingLoad(&params.navigated_or_inserted_contents->GetController());
}

SessionBridgeTest::SessionBridgeTest() = default;

SessionBridgeTest::~SessionBridgeTest() = default;

void SessionBridgeTest::SetUp() {
  AhoiBrowserWindowTest::SetUp();
  if (HasFatalFailure()) {
    return;
  }
  workspace_service_ = WorkspaceServiceFactory::GetForProfile(profile());
  bridge_ = SessionBridgeFactory::GetForProfile(profile());
  ASSERT_TRUE(workspace_service_);
  ASSERT_TRUE(bridge_);
  ASSERT_TRUE(bridge_->is_operational());
  base::RunLoop ready;
  bridge_->RunWhenReadyForTesting(ready.QuitClosure());
  ready.Run();
  ASSERT_TRUE(bridge_->is_ready());
}

void SessionBridgeTest::FlushPersistence() {
  base::RunLoop flushed;
  bridge_->FlushPersistenceForTesting(flushed.QuitClosure());
  flushed.Run();
}

}  // namespace ahoi::test_support
