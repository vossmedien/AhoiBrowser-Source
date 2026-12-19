// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <memory>

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"

namespace ahoi {
namespace {

class NavigationSurfaceControllerLayoutTest : public views::ViewsTestBase {};

TEST_F(NavigationSurfaceControllerLayoutTest,
       FloatingRowIsInsetInsideContentCard) {
  namespace vs = visual_style;
  EXPECT_EQ(12, vs::kContentCardInset);
  EXPECT_EQ(12, vs::kNavigationSurfaceHorizontalInset);
  EXPECT_EQ(24, vs::NavigationSurfaceLeadingInset(vs::kContentCardInset));
  EXPECT_EQ(12, vs::NavigationSurfaceLeadingInset(0));
  EXPECT_EQ(24, vs::kNavigationSurfaceTrailingInset);
  EXPECT_EQ(24, vs::kNavigationSurfaceTopInset);
  EXPECT_GT(vs::kNavigationSurfaceTopInset - vs::kNavigationSurfaceRevealOffset,
            vs::kContentCardInset);
}

TEST_F(NavigationSurfaceControllerLayoutTest,
       OnlyToolbarAnchoredNonModalBubbleKeepsNavigationVisible) {
  views::View root;
  views::View* const toolbar =
      root.AddChildView(std::make_unique<views::View>());
  views::View* const page = root.AddChildView(std::make_unique<views::View>());
  views::View* const toolbar_anchor =
      toolbar->AddChildView(std::make_unique<views::View>());
  views::View* const page_anchor =
      page->AddChildView(std::make_unique<views::View>());

  EXPECT_TRUE(
      IsToolbarAnchoredNavigationBubble(false, toolbar_anchor, toolbar));
  EXPECT_FALSE(IsToolbarAnchoredNavigationBubble(false, page_anchor, toolbar));
  EXPECT_FALSE(IsToolbarAnchoredNavigationBubble(false, nullptr, toolbar));
  EXPECT_FALSE(
      IsToolbarAnchoredNavigationBubble(true, toolbar_anchor, toolbar));
}

TEST_F(NavigationSurfaceControllerLayoutTest,
       DomainPillCopyControlUsesOnlyItsSafeCallback) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  controller.SetPageIdentity(
      {.domain = u"ahoi.dev",
       .security = NavigationPageIdentity::Security::kSecure,
       .web_page = true});

  int focus_requests = 0;
  int copy_requests = 0;
  controller.SetFocusLocationCallback(base::BindRepeating(
      [](int* requests) { ++*requests; }, &focus_requests));
  controller.SetCopyActivePageLinkCallback(base::BindRepeating(
      [](int* requests) {
        ++*requests;
        return true;
      },
      &copy_requests));

  NavigationDomainPillView* const pill = controller.domain_pill_for_testing();
  views::ImageButton* const copy = pill->copy_button_for_testing();
  ASSERT_TRUE(copy);
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  views::test::RunScheduledLayout(pill);
  EXPECT_TRUE(copy->GetVisible());
  EXPECT_TRUE(pill->BadgeBounds().Contains(gfx::PointF(copy->bounds().CenterPoint())));

  views::test::ButtonTestApi(copy).NotifyDefaultMouseClick();
  EXPECT_EQ(1, copy_requests);
  // Copy has its own event target and must never reveal or focus the address
  // field through the parent pill.
  EXPECT_EQ(0, focus_requests);
  const gfx::Point badge = copy->bounds().CenterPoint();
  pill->OnMouseEntered(ui::MouseEvent(ui::EventType::kMouseEntered, badge, badge,
                                      base::TimeTicks::Now(), 0, 0));
  EXPECT_FALSE(pill->is_engaged());
  const gfx::Point seam(badge.x(), kDomainPillTopInset + 1);
  pill->OnMouseMoved(ui::MouseEvent(ui::EventType::kMouseMoved, seam, seam,
                                    base::TimeTicks::Now(), 0, 0));
  EXPECT_TRUE(pill->is_engaged());
  controller.SetPageIdentity({.domain = u"settings"});
  EXPECT_FALSE(copy->GetVisible());
  controller.SetPageIdentity({});
  EXPECT_FALSE(copy->GetVisible());
}

}  // namespace
}  // namespace ahoi
