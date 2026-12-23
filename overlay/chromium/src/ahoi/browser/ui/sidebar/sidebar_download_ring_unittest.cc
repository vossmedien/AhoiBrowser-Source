// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_download_ring.h"

#include <memory>
#include <vector>

#include "content/public/test/mock_download_manager.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/test/views_test_base.h"

namespace ahoi::sidebar {
namespace {

TEST(SidebarDownloadRingTest, SumsRunningDownloads) {
  EXPECT_EQ(DownloadRingState(), DownloadRingStateFor({}));
  const DownloadRingState state =
      DownloadRingStateFor(std::vector<DownloadProgress>{
          {.received = 30, .total = 100}, {.received = 270, .total = 300}});
  EXPECT_EQ(2, state.count);
  EXPECT_DOUBLE_EQ(0.75, *state.fraction);
}

TEST(SidebarDownloadRingTest, UnknownSizeTurnsInsteadOfGuessing) {
  const DownloadRingState state =
      DownloadRingStateFor(std::vector<DownloadProgress>{
          {.received = 100, .total = 100}, {.received = 10 * 1024 * 1024}});
  EXPECT_FALSE(state.fraction);
  EXPECT_NEAR(0.25, state.turn, 0.01);
}

TEST(SidebarDownloadRingTest, NeverExceedsAFullRing) {
  // A server may announce less than it sends.
  EXPECT_DOUBLE_EQ(
      1, *DownloadRingStateFor(
              std::vector<DownloadProgress>{{.received = 200, .total = 100}})
              .fraction);
}

using SidebarDownloadRingViewTest = views::ViewsTestBase;

// Every window after the first one meets a download manager that is ready.
TEST_F(SidebarDownloadRingViewTest, AcceptsAManagerThatIsAlreadyReady) {
  testing::NiceMock<content::MockDownloadManager> manager;
  ON_CALL(manager, IsManagerInitialized())
      .WillByDefault(testing::Return(true));
  auto button = std::make_unique<views::LabelButton>(
      views::Button::PressedCallback(), u"Downloads");
  const size_t children = button->children().size();
  AddDownloadRing(button.get(), &manager);
  EXPECT_EQ(children + 1, button->children().size());
  EXPECT_EQ(u"Downloads", button->GetViewAccessibility().GetCachedName());
}

}  // namespace
}  // namespace ahoi::sidebar
