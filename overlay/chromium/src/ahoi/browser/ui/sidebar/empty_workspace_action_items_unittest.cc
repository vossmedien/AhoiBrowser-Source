// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// An empty workspace disables the print, translate and send-tab commands
// (0274). Pinned toolbar buttons invoke these action items for the active tab
// without asking the command controller. This covers the mechanism 0274
// relies on: the browser's command updater writes the command's state into
// the item, and a disabled item refuses a direct invocation. The empty state
// itself needs a BrowserView; the ACP journey on a built candidate covers it.
// Only the disabled path is invoked here: nothing is printed, translated or
// sent.

#include <utility>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/actions/actions.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

// A real Browser with its command controller and browser actions (M157 moved
// browser() and AddTab() out of the upstream fixture).
using EmptyWorkspaceActionItemsTest = test_support::AhoiBrowserWindowTest;

constexpr std::pair<int, actions::ActionId> kPinnedPageActions[] = {
    {IDC_PRINT, kActionPrint},
    {IDC_SHOW_TRANSLATE, kActionShowTranslate},
    {IDC_SEND_TAB_TO_SELF, kActionSendTabToSelf},
};

TEST_F(EmptyWorkspaceActionItemsTest, DisabledCommandDisablesItsPinnedItem) {
  AddTab(browser(), GURL("https://example.com/"));
  actions::ActionItem* const root =
      BrowserActions::From(browser())->root_action_item();
  ASSERT_TRUE(root);

  for (const auto& [command_id, action_id] : kPinnedPageActions) {
    SCOPED_TRACE(command_id);
    actions::ActionItem* const item =
        actions::ActionManager::Get().FindAction(action_id, root);
    ASSERT_TRUE(item);

    chrome::UpdateCommandEnabled(browser(), command_id, false);
    EXPECT_FALSE(item->GetEnabled());
    const int invocations = item->GetInvokeCount();
    item->InvokeAction();
    EXPECT_EQ(invocations, item->GetInvokeCount());
    EXPECT_FALSE(chrome::ExecuteCommand(browser(), command_id));
    EXPECT_EQ(invocations, item->GetInvokeCount());

    // Re-enabling the command, as leaving the empty state does, enables it.
    chrome::UpdateCommandEnabled(browser(), command_id, true);
    EXPECT_TRUE(item->GetEnabled());
  }
}

}  // namespace
}  // namespace ahoi::sidebar
