// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <memory>

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi {
namespace {

class NavigationSurfaceControllerLayoutTest : public views::ViewsTestBase {
 public:
  NavigationSurfaceControllerLayoutTest()
      : ViewsTestBase(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
};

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
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto& root = *widget->SetContentsView(std::make_unique<views::View>());
  widget->SetBounds(gfx::Rect(0, 0, 800, 640));
  widget->Show();
  auto* page = root.AddChildView(std::make_unique<views::View>());
  const gfx::Rect card(0, 12, 800, 600);
  page->SetBoundsRect(card);
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(card);
  task_environment()->FastForwardBy(base::Seconds(5));
  ASSERT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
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
  controller.Layout(card);
  views::test::RunScheduledLayout(pill);
  EXPECT_TRUE(copy->GetVisible());
  EXPECT_TRUE(pill->BadgeBounds().Contains(
      gfx::PointF(copy->bounds().CenterPoint())));

  page->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  copy->RequestFocus();
  ASSERT_TRUE(copy->HasFocus());
  const auto idle = kDomainPillIdleDelay + kDomainPillDimDuration * 2;
  task_environment()->FastForwardBy(idle);
  EXPECT_TRUE(copy->HasFocus());
  EXPECT_FLOAT_EQ(1.0f, copy->layer()->opacity());
  page->RequestFocus();
  ASSERT_TRUE(page->HasFocus());
  task_environment()->FastForwardBy(idle);
  EXPECT_FLOAT_EQ(0.0f, copy->layer()->opacity());

  gfx::Point target = copy->bounds().CenterPoint();
  views::View::ConvertPointToTarget(pill, &root, &target);
  EXPECT_EQ(page, root.GetEventHandlerForPoint(target));
  const gfx::Point seam(pill->width() / 2, kDomainPillTopInset + 1);
  const auto enter = [&]() {
    pill->OnMouseEntered(ui::MouseEvent(ui::EventType::kMouseEntered, seam,
                                        seam, base::TimeTicks::Now(), 0, 0));
  };
  const auto leave = [&]() {
    pill->OnMouseExited(ui::MouseEvent(ui::EventType::kMouseExited, target,
                                       target, base::TimeTicks::Now(), 0, 0));
  };
  // Passing through the frame cannot arm an invisible copy button.
  enter();
  leave();
  task_environment()->FastForwardBy(kDomainPillPeekDelay);
  EXPECT_EQ(page, root.GetEventHandlerForPoint(target));
  enter();
  task_environment()->FastForwardBy(kDomainPillPeekDelay + kDomainPillIdleDelay);
  EXPECT_FALSE(pill->is_engaged());
  EXPECT_EQ(copy, root.GetEventHandlerForPoint(target));
  views::test::ButtonTestApi(copy).NotifyDefaultMouseClick();
  EXPECT_EQ(1, copy_requests);
  EXPECT_EQ(0, focus_requests);
  leave();
  EXPECT_EQ(page, root.GetEventHandlerForPoint(target));
  EXPECT_EQ(card, page->bounds());

  // A move over the first content pixel used to open the entire toolbar.
  gfx::Point first_line(card.CenterPoint().x(), card.y());
  EXPECT_EQ(page, root.GetEventHandlerForPoint(first_line));
  views::View::ConvertPointToScreen(&root, &first_line);
  controller.MovePointerForTesting(first_line);
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
  gfx::Point edge(card.CenterPoint().x(), 0);
  views::View::ConvertPointToScreen(&root, &edge);
  controller.MovePointerForTesting(edge);
  EXPECT_NE(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
  controller.SetPageIdentity({.domain = u"settings"});
  EXPECT_FALSE(copy->GetVisible());
  controller.SetPageIdentity({});
  EXPECT_FALSE(copy->GetVisible());
}

TEST_F(NavigationSurfaceControllerLayoutTest,
       BadgeClearsTheFirstLineAndKeepsWarningsAvailable) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  auto* pill = controller.domain_pill_for_testing();
  const gfx::Rect card(190, 12, 810, 600);
  controller.Layout(card);
  const auto opacity = [pill] {
    return pill->domain_label_for_testing()->layer()->opacity();
  };
  controller.SetPageIdentity({.domain = u"extensionid"});
  EXPECT_FLOAT_EQ(0.0f, opacity());
  controller.SetPageIdentity({.domain = u"ahoi.dev", .web_page = true});
  EXPECT_FLOAT_EQ(1.0f, opacity());
  task_environment()->FastForwardBy(kDomainPillIdleDelay +
                                    kDomainPillDimDuration * 2);
  EXPECT_FLOAT_EQ(0.0f, opacity());
  EXPECT_FLOAT_EQ(1.0f, pill->seam_layer()->opacity());

  pill->SetMorphProgress(0.0, /*reduced_motion=*/true, /*revealing=*/false);
  controller.SetPageIdentity({.domain = u"example.com", .web_page = true});
  EXPECT_FLOAT_EQ(1.0f, opacity());
  const gfx::Point near(card.CenterPoint().x(), card.y());
  pill->UpdatePagePointer(near);
  EXPECT_FLOAT_EQ(0.0f, opacity());
  pill->UpdatePagePointer(card.CenterPoint());
  EXPECT_FLOAT_EQ(0.0f, opacity());
  controller.SetPageIdentity(
      {.domain = u"example.com",
       .security = NavigationPageIdentity::Security::kWarning,
       .web_page = true});
  EXPECT_FLOAT_EQ(1.0f, opacity());
  pill->UpdatePagePointer(near);
  EXPECT_FLOAT_EQ(0.0f, opacity());
  pill->UpdatePagePointer(gfx::Point(near.x(), pill->bounds().bottom() + 16));
  EXPECT_FLOAT_EQ(0.0f, opacity());
  pill->UpdatePagePointer(card.CenterPoint());
  EXPECT_FLOAT_EQ(kDomainPillRestingOpacity, opacity());

  // A flush card never donates a hit area, even for the seam.
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  SkPath mask;
  ASSERT_TRUE(pill->GetHitTestMask(&mask));
  EXPECT_FALSE(mask.contains(pill->width() / 2.0f, 1));
}

TEST_F(NavigationSurfaceControllerLayoutTest,
       PointerThatLeftWithoutAnExitNeitherPeeksNorHidesAWarning) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto& root = *widget->SetContentsView(std::make_unique<views::View>());
  widget->SetBounds(gfx::Rect(0, 0, 800, 640));
  widget->Show();
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  const gfx::Rect card(0, 12, 800, 600);
  controller.Layout(card);
  task_environment()->FastForwardBy(base::Seconds(5));
  controller.SetPageIdentity(
      {.domain = u"example.com",
       .security = NavigationPageIdentity::Security::kWarning,
       .web_page = true});
  auto* pill = controller.domain_pill_for_testing();
  const auto move = [&](gfx::Point point) {
    views::View::ConvertPointToScreen(&root, &point);
    controller.MovePointerForTesting(point);
  };
  const gfx::Point near(card.CenterPoint().x(), card.y());
  const auto takes_badge_clicks = [pill] {
    SkPath mask;
    return pill->GetHitTestMask(&mask) &&
           mask.contains(pill->width() / 2.0f, kDomainPillFrameHeight + 4);
  };

  // The page takes the pointer within the peek delay and Views sends no exit.
  const gfx::Point seam(pill->width() / 2, kDomainPillTopInset + 1);
  const ui::MouseEvent enter(ui::EventType::kMouseEntered, seam, seam,
                             base::TimeTicks(), 0, 0);
  pill->OnMouseEntered(enter);
  move(near);
  task_environment()->FastForwardBy(kDomainPillPeekDelay * 2);
  EXPECT_FALSE(takes_badge_clicks());

  // The pointer leaves the first line while the keyboard shows the row.
  controller.TapCommandKeyForTesting();
  task_environment()->FastForwardBy(base::Seconds(1));
  ASSERT_NE(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
  move(card.CenterPoint());
  controller.SetCommandKeyHeldForTesting(true);
  controller.TapCommandKeyForTesting();
  task_environment()->FastForwardBy(base::Seconds(5));
  ASSERT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
  EXPECT_GE(pill->domain_label_for_testing()->layer()->opacity(),
            kDomainPillRestingOpacity);
}

}  // namespace
}  // namespace ahoi
