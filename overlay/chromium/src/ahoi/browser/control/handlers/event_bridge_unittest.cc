// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// WP-06 acceptance for the event bridge: tab.created (AC-28), no events after
// unsubscribe (AC-29) and subscriptions that do not survive Stop()/the owning
// connection (AC-30), plus the payload ids the read tools publish.
//
// BUILD: the owning test target needs `//base`, `//components/split_tabs`,
// `//components/tabs:public`, `//chrome/browser/ui/tabs:tab_strip`,
// `//chrome/browser/ui/browser_window`, `//chrome/test:test_support`,
// `//content/public/test:test_support` and the Ahoi `session` target.

#include "ahoi/browser/control/handlers/event_bridge.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/split_actions.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/browser_with_test_window_test.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control {

namespace {

// FindString returns a pointer in this revision; tests read it as a string.
std::string StringOr(const std::string* value) {
  return value ? *value : std::string();
}


// One delivered notification, kept as its serialized params so a test can look
// at exactly what a client would receive.
using DeliveredNotification = base::DictValue;

const base::DictValue* PayloadOf(const DeliveredNotification& notification) {
  return notification.FindDict("payload");
}

// Records every delivered notification as its serialized params.
EventBridge::Callback RecordInto(
    std::vector<DeliveredNotification>* delivered) {
  return base::BindRepeating(
      [](std::vector<DeliveredNotification>* out,
         const Notification& notification) {
        out->push_back(notification.params.Clone());
      },
      delivered);
}

// The `subscribed` field of an events.subscribe/events.unsubscribe result.
std::vector<std::string> SubscribedOf(const ControlResult& result) {
  std::vector<std::string> names;
  const base::ListValue* subscribed = result.value.FindList("subscribed");
  if (!subscribed) {
    return names;
  }
  for (const base::Value& entry : *subscribed) {
    if (const std::string* name = entry.GetIfString()) {
      names.push_back(*name);
    }
  }
  return names;
}

std::vector<std::string> TabIdsOf(const base::DictValue& payload) {
  std::vector<std::string> ids;
  const base::ListValue* tab_ids = payload.FindList("tabIds");
  if (!tab_ids) {
    return ids;
  }
  for (const base::Value& entry : *tab_ids) {
    if (const std::string* id = entry.GetIfString()) {
      ids.push_back(*id);
    }
  }
  return ids;
}

class EventBridgeTest : public BrowserWithTestWindowTest {
 public:
  EventBridgeTest() = default;
  ~EventBridgeTest() override = default;

  void SetUp() override {
    BrowserWithTestWindowTest::SetUp();
    workspace_service_ = WorkspaceServiceFactory::GetForProfile(profile());
    session_bridge_ = SessionBridgeFactory::GetForProfile(profile());
    ASSERT_TRUE(workspace_service_);
    ASSERT_TRUE(session_bridge_);
    ASSERT_TRUE(session_bridge_->is_operational());
    base::RunLoop ready;
    session_bridge_->RunWhenReadyForTesting(ready.QuitClosure());
    ready.Run();
    ASSERT_TRUE(session_bridge_->is_ready());
  }

  // Subscribes to `event` and records every notification in `delivered`.
  EventBridge::SubscriptionId Subscribe(
      EventBridge& bridge,
      std::string event,
      std::vector<DeliveredNotification>* delivered) {
    ControlResult result =
        bridge.Subscribe(std::move(event), RecordInto(delivered));
    EXPECT_TRUE(result.ok) << result.error_message;
    const std::optional<int> id = result.value.FindInt("subscriptionId");
    EXPECT_TRUE(id.has_value());
    return id.value_or(EventBridge::kNoSubscription);
  }

 protected:
  raw_ptr<WorkspaceService> workspace_service_ = nullptr;
  raw_ptr<SessionBridge> session_bridge_ = nullptr;
};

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

// AC-28: opening a tab publishes tab.created with the id `tab.list` reports.
TEST_F(EventBridgeTest, TabCreatedCarriesThePublishedTabId) {
  int revision = 41;
  EventBridge bridge(
      base::BindRepeating([](int* value) { return *value; }, &revision));
  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kTabCreated, &delivered));
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  ASSERT_TRUE(bridge.is_started());

  AddTab(browser(), GURL("https://example.test/opened"));
  ASSERT_EQ(1u, delivered.size());

  const DeliveredNotification& notification = delivered.front();
  EXPECT_EQ(EventBridge::kTabCreated,
            StringOr(notification.FindString("event")));
  EXPECT_EQ(revision, notification.FindInt("revision"));
  const base::DictValue* payload = PayloadOf(notification);
  ASSERT_TRUE(payload);
  tabs::TabInterface* tab = browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(tab);
  EXPECT_EQ(tab_actions::TabIdForTab(*session_bridge_, *tab),
            StringOr(payload->FindString("tabId")));
  EXPECT_EQ("https://example.test/opened",
            StringOr(payload->FindString("url")));
  EXPECT_EQ(0, payload->FindInt("index"));
  // AddTab() prepends, so the new tab is the first one in the strip.
  EXPECT_EQ(tab, browser()->GetTabStripModel()->GetTabAtIndex(0));
}

TEST_F(EventBridgeTest, UnknownEventIsInvalidParams) {
  EventBridge bridge;
  const ControlResult result =
      bridge.Subscribe("tab.moved", base::RepeatingCallback<void(
                                        const Notification&)>());
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);
  EXPECT_EQ(0u, bridge.subscription_count());
  EXPECT_FALSE(EventBridge::IsKnownEvent("tab.moved"));
  EXPECT_TRUE(EventBridge::IsKnownEvent("navigation.committed"));

  // A known event with an empty callback is rejected the same way, so a
  // handler can never register a subscription that silently drops events.
  const ControlResult no_callback =
      bridge.Subscribe(EventBridge::kTabCreated, EventBridge::Callback());
  EXPECT_FALSE(no_callback.ok);
  EXPECT_EQ("invalid_params", no_callback.error_code);

  // A set with one unknown name is rejected as a whole: nothing is registered.
  const ControlResult mixed = bridge.Subscribe(
      std::vector<std::string>{EventBridge::kTabCreated, "tab.moved"},
      base::BindRepeating([](const Notification&) {}));
  EXPECT_FALSE(mixed.ok);
  EXPECT_EQ("invalid_params", mixed.error_code);

  const ControlResult empty = bridge.Subscribe(
      std::vector<std::string>(),
      base::BindRepeating([](const Notification&) {}));
  EXPECT_FALSE(empty.ok);
  EXPECT_EQ("invalid_params", empty.error_code);
  EXPECT_EQ(0u, bridge.subscription_count());
}

// AC-29: after unsubscribe no further events of that subscription arrive.
TEST_F(EventBridgeTest, UnsubscribeStopsDelivery) {
  EventBridge bridge;
  std::vector<DeliveredNotification> delivered;
  const EventBridge::SubscriptionId id =
      Subscribe(bridge, EventBridge::kTabCreated, &delivered);
  ASSERT_NE(EventBridge::kNoSubscription, id);
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());

  AddTab(browser(), GURL("https://example.test/first"));
  ASSERT_EQ(1u, delivered.size());

  EXPECT_TRUE(bridge.Unsubscribe(id));
  EXPECT_FALSE(bridge.Unsubscribe(id));
  EXPECT_EQ(0u, bridge.subscription_count());
  AddTab(browser(), GURL("https://example.test/second"));
  EXPECT_EQ(1u, delivered.size());
}

// The published `events.subscribe`/`events.unsubscribe` shape: one subscription
// carries several names, reports them in contract order and drops them one by
// one without affecting the others (AC-29).
TEST_F(EventBridgeTest, SubscriptionCarriesSeveralNames) {
  EventBridge bridge;
  std::vector<DeliveredNotification> delivered;
  const ControlResult result = bridge.Subscribe(
      std::vector<std::string>{EventBridge::kTabClosed, EventBridge::kTabCreated},
      RecordInto(&delivered));
  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(1u, bridge.subscription_count());
  // Contract order, not request order.
  EXPECT_EQ(std::vector<std::string>({EventBridge::kTabCreated,
                                      EventBridge::kTabClosed}),
            SubscribedOf(result));
  const std::optional<int> id = result.value.FindInt("subscriptionId");
  ASSERT_TRUE(id.has_value());
  ASSERT_NE(EventBridge::kNoSubscription, *id);

  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  AddTab(browser(), GURL("https://example.test/first"));
  ASSERT_EQ(1u, delivered.size());

  const ControlResult removed =
      bridge.Unsubscribe(*id, {EventBridge::kTabCreated});
  ASSERT_TRUE(removed.ok) << removed.error_message;
  EXPECT_EQ(std::vector<std::string>({EventBridge::kTabClosed}),
            SubscribedOf(removed));

  // tab.created is gone, tab.closed still arrives.
  AddTab(browser(), GURL("https://example.test/second"));
  EXPECT_EQ(1u, delivered.size());
  browser()->GetTabStripModel()->CloseWebContentsAt(
      0, TabCloseTypes::CLOSE_NONE);
  ASSERT_EQ(2u, delivered.size());
  EXPECT_EQ(EventBridge::kTabClosed,
            StringOr(delivered.back().FindString("event")));

  // An empty name list drops the whole subscription, like the connection end.
  const ControlResult all = bridge.Unsubscribe(*id, {});
  ASSERT_TRUE(all.ok) << all.error_message;
  EXPECT_TRUE(SubscribedOf(all).empty());
  EXPECT_EQ(0u, bridge.subscription_count());
  EXPECT_FALSE(bridge.Unsubscribe(*id));
  EXPECT_EQ("not_found", bridge.Unsubscribe(*id, {}).error_code);
}

// AC-30: subscriptions end with Stop(), i.e. with the connection that owns
// them; a stopped bridge never emits and keeps no subscription.
TEST_F(EventBridgeTest, StopEndsEventsAndDropsSubscriptions) {
  EventBridge bridge;
  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kTabCreated, &delivered));
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  ASSERT_TRUE(bridge.is_started());

  bridge.Stop();
  EXPECT_FALSE(bridge.is_started());
  EXPECT_EQ(0u, bridge.subscription_count());
  EXPECT_EQ(0u, bridge.observed_window_count());

  AddTab(browser(), GURL("https://example.test/after-stop"));
  EXPECT_TRUE(delivered.empty());
}

TEST_F(EventBridgeTest, TabClosedReportsTheClosedTab) {
  EventBridge bridge;
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  AddTab(browser(), GURL("https://example.test/closing"));
  tabs::TabInterface* closing = browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(closing);
  const std::string closing_id =
      tab_actions::TabIdForTab(*session_bridge_, *closing);

  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kTabClosed, &delivered));
  browser()->GetTabStripModel()->CloseWebContentsAt(
      0, TabCloseTypes::CLOSE_NONE);
  ASSERT_EQ(1u, delivered.size());

  const base::DictValue* payload = PayloadOf(delivered.front());
  ASSERT_TRUE(payload);
  EXPECT_EQ(closing_id, StringOr(payload->FindString("tabId")));
  EXPECT_EQ("https://example.test/closing",
            StringOr(payload->FindString("url")));
  EXPECT_FALSE(payload->FindBool("stillOpen").value_or(true));
}

TEST_F(EventBridgeTest, NavigationCommittedReportsTheCommittedUrl) {
  AddTab(browser(), GURL("about:blank"));
  tabs::TabInterface* tab = browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(tab);
  ASSERT_TRUE(tab->GetContents());

  EventBridge bridge;
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kNavigationCommitted, &delivered));

  NavigateAndCommitActiveTab(GURL("https://example.test/committed"));
  ASSERT_EQ(1u, delivered.size());

  const base::DictValue* payload = PayloadOf(delivered.front());
  ASSERT_TRUE(payload);
  EXPECT_EQ(tab_actions::TabIdForTab(*session_bridge_, *tab),
            StringOr(payload->FindString("tabId")));
  EXPECT_EQ("https://example.test/committed",
            StringOr(payload->FindString("url")));
  EXPECT_FALSE(payload->FindBool("sameDocument").value_or(true));
}

TEST_F(EventBridgeTest, WorkspaceActivatedReportsTheWorkspaceId) {
  const std::optional<base::Uuid> window_id =
      session_bridge_->GetWindowId(browser());
  ASSERT_TRUE(window_id);
  const tab_tree::Workspace first = MakeWorkspace(u"First", "a");
  const tab_tree::Workspace second = MakeWorkspace(u"Second", "b");
  ASSERT_TRUE(workspace_service_->ReplaceWorkspaces({first, second}));
  task_environment()->RunUntilIdle();

  EventBridge bridge;
  bridge.Start(browser()->GetTabStripModel(), session_bridge_, browser());
  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kWorkspaceActivated, &delivered));

  // Activate a workspace that is not the current one, so the activation is a
  // real state change even if reconciliation picked one already.
  const std::optional<base::Uuid> active =
      workspace_service_->GetActiveWorkspace(*window_id);
  const base::Uuid target =
      active && *active == first.id ? second.id : first.id;
  ASSERT_TRUE(workspace_service_->SetActiveWorkspace(
      *window_id, target, WorkspaceActivationSource::kKeyboard));
  ASSERT_EQ(1u, delivered.size());

  const base::DictValue* payload = PayloadOf(delivered.front());
  ASSERT_TRUE(payload);
  EXPECT_EQ(target.AsLowercaseString(),
            StringOr(payload->FindString("workspaceId")));
  EXPECT_EQ(window_id->AsLowercaseString(),
            StringOr(payload->FindString("windowId")));
}

TEST_F(EventBridgeTest, SplitChangedReportsMembersAndLayout) {
  AddTab(browser(), GURL("https://example.test/left"));
  AddTab(browser(), GURL("https://example.test/right"));
  TabStripModel* model = browser()->GetTabStripModel();
  tabs::TabInterface* left = model->GetTabAtIndex(1);
  tabs::TabInterface* right = model->GetTabAtIndex(0);
  ASSERT_TRUE(left);
  ASSERT_TRUE(right);

  EventBridge bridge;
  bridge.Start(model, session_bridge_, browser());
  std::vector<DeliveredNotification> delivered;
  ASSERT_NE(EventBridge::kNoSubscription,
            Subscribe(bridge, EventBridge::kSplitChanged, &delivered));

  const split_tabs::SplitTabId split = model->AddToNewSplit(
      {model->GetIndexOfTab(left), model->GetIndexOfTab(right)},
      split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kExtensionsApi);
  ASSERT_FALSE(delivered.empty());

  const base::DictValue* payload = PayloadOf(delivered.back());
  ASSERT_TRUE(payload);
  EXPECT_EQ(SplitIdToString(split),
            StringOr(payload->FindString("splitId")));
  EXPECT_EQ("side_by_side",
            StringOr(payload->FindString("layout")));
  EXPECT_EQ(2, payload->FindInt("paneCount"));
  const std::vector<std::string> tab_ids = TabIdsOf(*payload);
  ASSERT_EQ(2u, tab_ids.size());
  // Pane order is the model's, so only membership is asserted here.
  EXPECT_NE(tab_ids.end(),
            std::find(tab_ids.begin(), tab_ids.end(),
                      tab_actions::TabIdForTab(*session_bridge_, *left)));
  EXPECT_NE(tab_ids.end(),
            std::find(tab_ids.begin(), tab_ids.end(),
                      tab_actions::TabIdForTab(*session_bridge_, *right)));
}

}  // namespace

}  // namespace ahoi::control
