// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// #84 K4: an event of a private window reaches a subscriber only when its
// token holds `read_private`. The bridge runs its real classification and
// delivery (OnBrowserCreated/OnBrowserClosed → ClassifyWindow → Emit) against
// mock windows of a regular profile, its off-the-record child and an
// unrelated profile; no browser is started.

#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_registry_events.h"
#include "ahoi/browser/control/handlers/event_bridge.h"
#include "base/functional/bind.h"
#include "base/power_monitor/power_observer.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/test/mock_browser_window_interface.h"
#include "chrome/test/base/testing_profile.h"
#include "components/sessions/core/session_id.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

using ::testing::NiceMock;
using ::testing::Return;
using ::testing::ReturnRef;

using Seen = std::vector<std::string>;

// Records "<event>" or "<event>:private" per delivered notification.
EventBridge::Callback RecordInto(Seen* seen) {
  return base::BindRepeating(
      [](Seen* out, const Notification& notification) {
        const std::string* event = notification.params.FindString("event");
        const std::optional<bool> is_private =
            notification.params.FindBoolByDottedPath("payload.isPrivate");
        out->push_back((event ? *event : std::string()) +
                       (is_private.value_or(false) ? ":private" : ""));
      },
      seen);
}

class EventBridgePrivateWindowTest : public testing::Test {
 protected:
  void SetUp() override {
    Profile* off_the_record =
        profile_.GetPrimaryOTRProfile(/*create_if_needed=*/true);
    ASSERT_TRUE(off_the_record);
    ON_CALL(regular_, GetProfile()).WillByDefault(Return(&profile_));
    ON_CALL(regular_, GetSessionID()).WillByDefault(ReturnRef(regular_id_));
    ON_CALL(private_, GetProfile()).WillByDefault(Return(off_the_record));
    ON_CALL(private_, GetSessionID()).WillByDefault(ReturnRef(private_id_));
    ON_CALL(foreign_, GetProfile()).WillByDefault(Return(&other_profile_));
    ON_CALL(foreign_, GetSessionID()).WillByDefault(ReturnRef(foreign_id_));
    bridge_.BindProfileForTesting(&profile_);
  }

  // Subscribes to the window events with the rules a token of `scopes` gets.
  void SubscribeWindows(const ScopeSet& scopes, Seen* seen) {
    const ControlResult result = bridge_.Subscribe(
        {EventBridge::kWindowOpened, EventBridge::kWindowClosed},
        EventOptionsFor(scopes, /*full_urls=*/false), RecordInto(seen));
    ASSERT_TRUE(result.ok) << result.error_message;
  }

  BrowserCollectionObserver& windows() { return bridge_; }

  content::BrowserTaskEnvironment environment_;
  TestingProfile profile_;
  TestingProfile other_profile_;
  const SessionID regular_id_ = SessionID::NewUnique();
  const SessionID private_id_ = SessionID::NewUnique();
  const SessionID foreign_id_ = SessionID::NewUnique();
  NiceMock<MockBrowserWindowInterface> regular_;
  NiceMock<MockBrowserWindowInterface> private_;
  NiceMock<MockBrowserWindowInterface> foreign_;
  EventBridge bridge_;
};

TEST_F(EventBridgePrivateWindowTest, PrivateNeedsReadPrivate) {
  Seen without;
  Seen with;
  SubscribeWindows({Scope::kReadStructure, Scope::kAdmin}, &without);
  SubscribeWindows({Scope::kReadStructure, Scope::kReadPrivate}, &with);

  windows().OnBrowserCreated(&private_);
  windows().OnBrowserClosed(&private_);
  // Not even `admin` makes a private window visible.
  EXPECT_TRUE(without.empty());
  EXPECT_EQ(with, (Seen{"window.opened:private", "window.closed:private"}));

  // A regular window reaches both; a window of another profile reaches none.
  windows().OnBrowserClosed(&regular_);
  windows().OnBrowserClosed(&foreign_);
  EXPECT_EQ(without, (Seen{"window.closed"}));
  EXPECT_EQ(with, (Seen{"window.opened:private", "window.closed:private",
                        "window.closed"}));
}

TEST_F(EventBridgePrivateWindowTest, SystemEventsReachEveryone) {
  Seen seen;
  const ControlResult result = bridge_.Subscribe(
      {EventBridge::kSystemSuspended, EventBridge::kSystemResumed},
      EventOptionsFor({Scope::kReadStructure}, /*full_urls=*/false),
      RecordInto(&seen));
  ASSERT_TRUE(result.ok) << result.error_message;
  base::PowerSuspendObserver& power = bridge_;
  power.OnSuspend();
  power.OnResume();
  EXPECT_EQ(seen, (Seen{"system.suspended", "system.resumed"}));
}

TEST(EventOptionsTest, OnlyReadPrivateIncludesPrivateWindows) {
  EXPECT_FALSE(EventOptionsFor({Scope::kReadStructure}, false).include_private);
  EXPECT_FALSE(
      EventOptionsFor({Scope::kAdmin, Scope::kPageScript}, false)
          .include_private);
  EXPECT_TRUE(EventOptionsFor({Scope::kReadStructure, Scope::kReadPrivate},
                              false)
                  .include_private);
  EXPECT_TRUE(EventOptionsFor({Scope::kReadStructure}, true).full_urls);
  EXPECT_FALSE(EventOptionsFor({Scope::kReadStructure}, false).full_urls);
}

}  // namespace
}  // namespace ahoi::control
