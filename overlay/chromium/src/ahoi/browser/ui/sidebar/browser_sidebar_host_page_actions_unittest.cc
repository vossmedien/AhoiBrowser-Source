// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The page commands of the sidebar and the command bar (copy link, reading
// mode) act on the page the window shows. An empty workspace shows none,
// while the shared tab model keeps another workspace's tab active.

#include <optional>

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_link_copy.h"
#include "base/uuid.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

class BrowserSidebarHostPageActionsTest
    : public test_support::SessionBridgeTest {
 protected:
  // A workspace with one page and an empty one, the page's workspace shown.
  void ShowPageWorkspace() {
    const std::optional<base::Uuid> harbour =
        bridge_->CreateWorkspace(u"Hafen", u"H", std::nullopt);
    const std::optional<base::Uuid> empty =
        bridge_->CreateWorkspace(u"Leer", u"L", std::nullopt);
    ASSERT_TRUE(harbour.has_value());
    ASSERT_TRUE(empty.has_value());
    harbour_ = *harbour;
    empty_ = *empty;
    task_environment()->RunUntilIdle();
    ASSERT_TRUE(Show(harbour_));
    AddTab(browser(), GURL("https://example.com/"));
    task_environment()->RunUntilIdle();
    ASSERT_TRUE(browser()->GetTabStripModel()->GetActiveTab());
  }

  bool Show(const base::Uuid& workspace) {
    return bridge_->SetActiveWorkspaceForWindow(
        browser(), workspace, WorkspaceActivationSource::kKeyboard);
  }

  base::Uuid harbour_;
  base::Uuid empty_;
};

TEST_F(BrowserSidebarHostPageActionsTest, EmptyWorkspaceOffersNoPageCommands) {
  ShowPageWorkspace();
  EXPECT_TRUE(CanCopyActivePageLink(browser()));

  ASSERT_TRUE(Show(empty_));
  // The tab model still holds the other workspace's page as its active tab.
  ASSERT_TRUE(browser()->GetTabStripModel()->GetActiveTab());
  EXPECT_FALSE(CanCopyActivePageLink(browser()));
  EXPECT_FALSE(CopyActivePageLink(browser(), PageLinkCopyFormat::kUrl));
  EXPECT_FALSE(CopyActivePageLink(browser(), PageLinkCopyFormat::kMarkdown));
  EXPECT_FALSE(CanOpenActivePageInReadingMode(browser()));
  EXPECT_FALSE(OpenActivePageInReadingMode(browser()));
}

TEST_F(BrowserSidebarHostPageActionsTest,
       ReturningToTheWorkspaceRestoresPageCommandsAtOnce) {
  ShowPageWorkspace();
  ASSERT_TRUE(Show(empty_));
  ASSERT_FALSE(CanCopyActivePageLink(browser()));

  // Same active tab as before, no tab activation in between.
  ASSERT_TRUE(Show(harbour_));
  EXPECT_TRUE(CanCopyActivePageLink(browser()));
}

}  // namespace
}  // namespace ahoi::sidebar
