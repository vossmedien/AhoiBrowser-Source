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

}  // namespace
}  // namespace ahoi
