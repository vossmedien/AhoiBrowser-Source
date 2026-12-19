// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <memory>

#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/layer.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"

namespace ahoi {
namespace {

class NavigationSurfaceFocusRevealTest : public views::ViewsTestBase {
 public:
  NavigationSurfaceFocusRevealTest()
      : ViewsTestBase(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
};

TEST_F(NavigationSurfaceFocusRevealTest,
       FocusRequestAcceptsInputOnTheFirstAnimatedFrame) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(gfx::Rect(0, 0, 800, 600));

  auto request = controller.RevealForOmniboxFocus();
  // One frame at the animation rate of 60 Hz.
  task_environment()->FastForwardBy(base::Milliseconds(17));
  EXPECT_TRUE(top->GetVisible());
  EXPECT_GT(top->layer()->opacity(), 0.0f);
  EXPECT_TRUE(top->GetCanProcessEventsWithinSubtree());
}

TEST_F(NavigationSurfaceFocusRevealTest,
       FullscreenShortcutStillOpensBarAfterEarlyCommandPeekRelease) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  const auto settle = [&]() {
    task_environment()->FastForwardBy(base::Seconds(5));
  };
  settle();
  ASSERT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());

  // Command+Shift reveals the hidden bar to kVisible, then Option or key-down
  // drops kCommandHeld into auto-hide just before the shortcut dispatches.
  controller.SetCommandKeyHeldForTesting(true);
  task_environment()->FastForwardBy(base::Seconds(1));
  ASSERT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  controller.SetCommandKeyHeldForTesting(false);
  ASSERT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());

  // The shortcut must pin the bar open rather than hiding it as "already open".
  EXPECT_TRUE(controller.ToggleAddressBarFromShortcut());
  settle();
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());

  // A second shortcut closes it again.
  EXPECT_TRUE(controller.ToggleAddressBarFromShortcut());
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
}

}  // namespace
}  // namespace ahoi
