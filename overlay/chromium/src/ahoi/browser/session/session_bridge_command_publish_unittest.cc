// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/command_service_factory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

using test_support::MakeSavedPage;

class CategoryCountObserver final : public CommandServiceObserver {
 public:
  void OnCommandIndexChanged(CommandItemType type) override {
    ++counts[type];
    if (quit_on_type && *quit_on_type == type && quit_closure) {
      std::move(quit_closure).Run();
    }
  }

  void Reset() { counts.clear(); }

  int Count(CommandItemType type) const {
    const auto it = counts.find(type);
    return it == counts.end() ? 0 : it->second;
  }

  std::map<CommandItemType, int> counts;
  std::optional<CommandItemType> quit_on_type;
  base::OnceClosure quit_closure;
};

}  // namespace

class SessionBridgeCommandPublishTest : public test_support::SessionBridgeTest {
 protected:
  void TriggerTabUiChanged(tabs::TabInterface* tab) {
    bridge_->OnTabUIChanged(tab);
  }

  bool CommandPublishTimerRunning() const {
    return bridge_->command_publish_timer_.IsRunning();
  }
};

TEST_F(SessionBridgeCommandPublishTest,
       SelectionOnlyAndPassiveUiChangeUpdateOnlyOpenTabs) {
  CommandService* command_service =
      CommandServiceFactory::GetForProfile(profile());
  ASSERT_TRUE(command_service);

  const auto workspaces = workspace_service_->ordered_workspaces();
  ASSERT_FALSE(workspaces.empty());
  tab_tree::TreeNode saved =
      MakeSavedPage(workspaces.front().id, GURL("https://saved.example/"));
  saved.title = u"Saved reference";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(saved));

  AddTab(browser(), GURL("https://one.example/"));
  AddTab(browser(), GURL("https://two.example/"));
  task_environment()->RunUntilIdle();
  // Flush any pending startup/insert coalesced publish before measuring.
  std::ignore = command_service->Query(u"saved", 10u);
  ASSERT_FALSE(CommandPublishTimerRunning());

  CategoryCountObserver observer;
  command_service->AddObserver(&observer);

  // Pure kSelectionOnly switch must update ONLY kOpenTab (no tree walk, no
  // kSavedPage/kFolder/kWorkspace replacement, no pending full timer).
  TabStripModel* model = browser()->GetTabStripModel();
  ASSERT_EQ(2, model->count());
  const int target_index = model->active_index() == 0 ? 1 : 0;
  model->ActivateTabAt(target_index);

  EXPECT_EQ(1, observer.Count(CommandItemType::kOpenTab));
  EXPECT_EQ(0, observer.Count(CommandItemType::kSavedPage));
  EXPECT_EQ(0, observer.Count(CommandItemType::kFolder));
  EXPECT_EQ(0, observer.Count(CommandItemType::kWorkspace));
  EXPECT_FALSE(CommandPublishTimerRunning());

  // Passive OnTabUIChanged without URL/title change must not trigger a tree
  // walk OR even a redundant kOpenTab notification (stable last_activated_at).
  observer.Reset();
  tabs::TabInterface* active_tab = model->GetActiveTab();
  ASSERT_TRUE(active_tab);
  TriggerTabUiChanged(active_tab);
  TriggerTabUiChanged(active_tab);

  EXPECT_EQ(0, observer.Count(CommandItemType::kOpenTab));
  EXPECT_EQ(0, observer.Count(CommandItemType::kSavedPage));
  EXPECT_EQ(0, observer.Count(CommandItemType::kFolder));
  EXPECT_EQ(0, observer.Count(CommandItemType::kWorkspace));
  EXPECT_FALSE(CommandPublishTimerRunning());

  command_service->RemoveObserver(&observer);
}

TEST_F(SessionBridgeCommandPublishTest,
       TreeMutationBurstCoalescesAndFlushesOnDemandForQuery) {
  CommandService* command_service =
      CommandServiceFactory::GetForProfile(profile());
  ASSERT_TRUE(command_service);
  const auto workspaces = workspace_service_->ordered_workspaces();
  ASSERT_FALSE(workspaces.empty());
  // Settle initial index before observing.
  std::ignore = command_service->Query(u"inbox", 10u);
  ASSERT_FALSE(CommandPublishTimerRunning());

  CategoryCountObserver observer;
  command_service->AddObserver(&observer);

  // Burst of 4 saved-page insertions must coalesce behind the 150ms timer
  // instead of synchronously traversing TabTreeStore 4 times.
  for (int i = 0; i < 4; ++i) {
    tab_tree::TreeNode page = MakeSavedPage(
        workspaces.front().id,
        GURL("https://burst.example/page-" + base::NumberToString(i)));
    page.title = u"Burst page " + base::NumberToString16(i);
    page.sort_key = "b" + base::NumberToString(i);
    ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
              bridge_->tab_tree_store()->CreateNode(page));
  }
  EXPECT_TRUE(CommandPublishTimerRunning());
  EXPECT_EQ(0, observer.Count(CommandItemType::kSavedPage));
  EXPECT_EQ(0, observer.Count(CommandItemType::kWorkspace));

  // Querying within the coalesce window flushes immediately in ONE pass.
  const std::vector<RankedCommand> results =
      command_service->Query(u"burst page 3", 10u);
  EXPECT_FALSE(CommandPublishTimerRunning());
  EXPECT_EQ(1, observer.Count(CommandItemType::kSavedPage));
  // Unchanged categories must not fire spurious notifications.
  EXPECT_EQ(0, observer.Count(CommandItemType::kWorkspace));
  EXPECT_NE(std::ranges::find_if(results,
                                 [](const RankedCommand& ranked) {
                                   return ranked.item.type ==
                                              CommandItemType::kSavedPage &&
                                          ranked.item.title == u"Burst page 3";
                                 }),
            results.end());

  // A subsequent burst also settles naturally when the 150ms timer expires.
  observer.Reset();
  tab_tree::TreeNode delayed = MakeSavedPage(
      workspaces.front().id, GURL("https://burst.example/delayed"));
  delayed.title = u"Delayed coalesce page";
  delayed.sort_key = "z";
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            bridge_->tab_tree_store()->CreateNode(delayed));
  EXPECT_TRUE(CommandPublishTimerRunning());

  base::RunLoop wait_for_timer;
  observer.quit_on_type = CommandItemType::kSavedPage;
  observer.quit_closure = wait_for_timer.QuitClosure();
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait_for_timer.QuitClosure(), base::Milliseconds(500));
  wait_for_timer.Run();

  EXPECT_FALSE(CommandPublishTimerRunning());
  EXPECT_EQ(1, observer.Count(CommandItemType::kSavedPage));
  EXPECT_EQ(0, observer.Count(CommandItemType::kWorkspace));

  command_service->RemoveObserver(&observer);
}

// A page with a counting title saved the tree for every step, which cancelled
// each sync capture in progress for as long as the page was open.
TEST_F(SessionBridgeCommandPublishTest, TickingTitleIsWrittenAtMostEveryTwoSec) {
  AddTab(browser(), GURL("https://ticking.example/"));
  base::RunLoop().RunUntilIdle();
  tabs::TabInterface* const tab =
      browser()->GetTabStripModel()->GetActiveTab();
  const auto node_id = bridge_->FindSharedTreeNodeIdForTab(tab);
  ASSERT_TRUE(node_id.has_value());
  const auto set_title = [&](const std::u16string& title) {
    content::WebContents* const contents = tab->GetContents();
    contents->UpdateTitleForEntry(
        contents->GetController().GetLastCommittedEntry(), title);
    TriggerTabUiChanged(tab);
  };
  const auto stored_title = [&] {
    tab_tree::TreeNode node;
    EXPECT_EQ(tab_tree::TabTreeStore::Result::kOk,
              bridge_->tab_tree_store()->GetNode(*node_id, &node));
    return node.title;
  };
  set_title(u"Count 1");
  EXPECT_EQ(u"Count 1", stored_title());
  set_title(u"Count 2");
  set_title(u"Count 3");
  EXPECT_EQ(u"Count 1", stored_title());
  // The last title always arrives.
  EXPECT_TRUE(
      base::test::RunUntil([&] { return stored_title() == u"Count 3"; }));
}

}  // namespace ahoi
