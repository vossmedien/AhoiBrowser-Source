// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sync_status/sync_status_panel.h"
#include "ahoi/browser/ui/sync_status/sync_status_summary.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/widget_test.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sync_status {
namespace {

using Reason = sync::SyncStatusReason;

base::Time Now() {
  return base::Time::UnixEpoch() + base::Days(20000);
}

sync::DeviceRecord MakeDevice(std::string name, base::TimeDelta age) {
  return {.id = base::Uuid::GenerateRandomV4(),
          .type = sync::DeviceType::kMacDesktop,
          .display_name = std::move(name),
          .last_seen = Now() - age};
}

std::vector<std::u16string> Names(const std::vector<Device>& devices) {
  std::vector<std::u16string> names;
  for (const Device& device : devices) {
    names.push_back(device.name);
  }
  return names;
}

TEST(SyncStatusSummaryTest, EveryStateHasASentenceAndATone) {
  for (int value = 0; value <= static_cast<int>(Reason::kReady); ++value) {
    const Reason reason = static_cast<Reason>(value);
    EXPECT_FALSE(StatusText(reason).empty()) << value;
    EXPECT_EQ(reason == Reason::kOff, ToneFor(reason) == Tone::kOff) << value;
    EXPECT_EQ(reason == Reason::kReady, ToneFor(reason) == Tone::kReady)
        << value;
  }
}

TEST(SyncStatusSummaryTest, SortsDevicesAndLeavesOutGoneOnes) {
  sync::DeviceTabsSnapshot snapshot;
  snapshot.devices = {MakeDevice("Yesterday", base::Days(1)),
                      MakeDevice("Online", base::Hours(2)),
                      MakeDevice("Here", base::Days(20)),
                      MakeDevice("Quit", base::Hours(3)),
                      MakeDevice("Gone", base::Days(8)),
                      MakeDevice("Retired", base::Minutes(1))};
  snapshot.devices[5].retired = true;
  snapshot.sessions = {
      {.device_id = snapshot.devices[1].id,
       .last_seen = Now() - base::Minutes(2)},
      // Ended properly, so it is not online although it was just seen.
      {.device_id = snapshot.devices[3].id,
       .last_seen = Now() - base::Minutes(1),
       .active = false}};
  const std::vector<Device> devices =
      DevicesToShow(snapshot, snapshot.devices[2].id, Now());
  EXPECT_EQ(
      (std::vector<std::u16string>{u"Here", u"Online", u"Quit", u"Yesterday"}),
      Names(devices));
  EXPECT_TRUE(devices[0].is_this_device);
  EXPECT_TRUE(devices[1].online);
  EXPECT_FALSE(devices[2].online);
}

TEST(SyncStatusSummaryTest, ShowsAtMostSixDevices) {
  sync::DeviceTabsSnapshot snapshot;
  for (int index = 0; index < 9; ++index) {
    snapshot.devices.push_back(
        MakeDevice(base::NumberToString(index), base::Hours(index)));
  }
  EXPECT_EQ(kMaxDevices, DevicesToShow(snapshot, base::Uuid(), Now()).size());
}

class SyncStatusPanelTest : public views::ViewsTestBase {};

TEST_F(SyncStatusPanelTest, OffersSyncingOnlyWhenItWorks) {
  int synced = 0;
  int opened = 0;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* const panel = widget->SetContentsView(std::make_unique<SyncStatusPanel>(
      base::BindRepeating([](int* count) { ++*count; },
                          base::Unretained(&synced)),
      base::BindRepeating([](int* count) { ++*count; },
                          base::Unretained(&opened))));
  panel->Update({.reason = Reason::kReady, .can_sync_now = true},
                {{.name = u"Studio", .online = true, .last_seen = Now()},
                 {.name = u"iPhone", .last_seen = Now() - base::Hours(3)}},
                Now());
  widget->Show();
  EXPECT_TRUE(panel->sync_now_button()->GetVisible());
  const ui::KeyEvent enter(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                           ui::EF_NONE);
  views::test::ButtonTestApi(panel->sync_now_button()).NotifyClick(enter);
  views::test::ButtonTestApi(panel->settings_button()).NotifyClick(enter);
  EXPECT_EQ(1, synced);
  EXPECT_EQ(1, opened);

  panel->settings_button()->RequestFocus();
  panel->Update({.reason = Reason::kICloudAccountUnavailable}, {}, Now());
  EXPECT_FALSE(panel->sync_now_button()->GetVisible());
  EXPECT_TRUE(panel->settings_button()->HasFocus());
}

}  // namespace
}  // namespace ahoi::sync_status
