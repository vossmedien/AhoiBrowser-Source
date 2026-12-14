// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <memory>

#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/shell/navigation_page_identity.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/test/run_until.h"
#include "cc/layers/layer.h"
#include "cc/trees/layer_tree_host.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_not_drawn.h"
#include "ui/compositor/layer_test_api.h"
#include "ui/compositor/test/draw_waiter_for_test.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi {
namespace {

class NavigationSurfaceControllerTest : public views::ViewsTestBase {};

class OmniboxNavigationSurfaceControllerTest : public views::ViewsTestBase {
 public:
  OmniboxNavigationSurfaceControllerTest()
      : ViewsTestBase(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
};

TEST_F(OmniboxNavigationSurfaceControllerTest,
       FocusRequestRevealsAnimatedAndReleasesFailedNestedRequests) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  auto controller = std::make_unique<NavigationSurfaceController>(
      &root, top, toolbar, u"Reveal navigation");
  controller->Layout(gfx::Rect(0, 0, 800, 600));
  ASSERT_FALSE(top->GetVisible());

  auto outer_request = controller->RevealForOmniboxFocus();
  // The row is there for the focus at once and slides in (#122).
  EXPECT_TRUE(top->GetVisible());
  EXPECT_NE(NavigationSurfaceState::State::kHidden,
            controller->state_for_testing());
  task_environment()->FastForwardBy(base::Seconds(1));
  EXPECT_FLOAT_EQ(1.0f, top->layer()->opacity());
  EXPECT_TRUE(top->layer()->transform().IsIdentity());
  EXPECT_TRUE(top->GetCanProcessEventsWithinSubtree());
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller->state_for_testing());
  auto inner_request = controller->RevealForOmniboxFocus();
  outer_request.RunAndReset();
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller->state_for_testing());

  // No focus was acquired: releasing the last provisional lease must permit
  // normal auto-hide, rather than permanently pinning navigation open.
  inner_request.RunAndReset();
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller->state_for_testing());

  auto closing_request = controller->RevealForOmniboxFocus();
  controller.reset();
  closing_request.RunAndReset();  // A closing window invalidates the weak lease.
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       PopupKeepsEditorVisibleWithoutViewsFocusAndPreservesFullscreenLease) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.SetOmniboxPopupVisible(true);
  controller.MouseMovedOutOfHost();
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  EXPECT_TRUE(top->GetVisible());
  EXPECT_FLOAT_EQ(1.0f, top->layer()->opacity());
  EXPECT_TRUE(top->layer()->transform().IsIdentity());

  controller.SetFullscreenActive(true);
  controller.SetOmniboxPopupVisible(false);
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  controller.SetFullscreenActive(false);
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       CommandTapTogglesWhileHoldStaysARevealOnly) {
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

  // Tap: the release must not start the auto-hide.
  controller.SetCommandKeyHeldForTesting(true);
  controller.TapCommandKeyForTesting();
  controller.SetCommandKeyHeldForTesting(false);
  settle();
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());

  // The next tap closes at once rather than after the auto-hide delay.
  controller.SetCommandKeyHeldForTesting(true);
  controller.TapCommandKeyForTesting();
  controller.SetCommandKeyHeldForTesting(false);
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());

  // A hold without a tap keeps the old reveal: gone after the delay.
  controller.SetCommandKeyHeldForTesting(true);
  settle();
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  controller.SetCommandKeyHeldForTesting(false);
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  settle();
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       CommandTapClosesASurfaceThatWasAlreadyOpen) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  {
    auto request = controller.RevealForOmniboxFocus();
    task_environment()->FastForwardBy(base::Seconds(1));
  }
  ASSERT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());

  controller.SetCommandKeyHeldForTesting(true);
  controller.TapCommandKeyForTesting();
  controller.SetCommandKeyHeldForTesting(false);
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       CommandTapDoesNotCloseASurfaceInUse) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.SetOmniboxPopupVisible(true);

  controller.SetCommandKeyHeldForTesting(true);
  controller.TapCommandKeyForTesting();
  controller.SetCommandKeyHeldForTesting(false);
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
}

// The toolbar bubble's widget closes without moving focus in the browser
// window, as an extension popup does (user report, 31 October 2026).
TEST_F(OmniboxNavigationSurfaceControllerTest,
       ClosingAToolbarBubbleReleasesItsLeaseWithoutAFocusChange) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* const root = widget->SetContentsView(std::make_unique<views::View>());
  auto* top = root->AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  auto* anchor = toolbar->AddChildView(std::make_unique<views::View>());
  widget->SetBounds(gfx::Rect(0, 0, 400, 300));
  widget->Show();
  NavigationSurfaceController controller(root, top, toolbar,
                                         u"Reveal navigation");
  task_environment()->FastForwardBy(base::Seconds(5));
  ASSERT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());

  views::BubbleDialogDelegate bubble(views::BubbleAnchor(anchor),
                                    views::BubbleBorder::TOP_LEFT);
  bubble.SetContentsView(std::make_unique<views::View>());
  std::unique_ptr<views::Widget> bubble_widget =
      views::BubbleDialogDelegate::CreateBubble(&bubble);
  bubble_widget->Show();
  EXPECT_NE(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());

  bubble_widget->CloseNow();
  task_environment()->FastForwardBy(base::Seconds(5));
  EXPECT_EQ(NavigationSurfaceState::State::kHidden,
            controller.state_for_testing());
}

// A focus or hover update can run while a bubble is between
// OnWidgetDestroying and OnWidgetDestroyed. The bubble must not stay observed
// once it is freed, or closing the browser window crashes in teardown.
TEST_F(OmniboxNavigationSurfaceControllerTest,
       UpdateDuringBubbleTeardownLeavesNoObservedFreedWidget) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* const root = widget->SetContentsView(std::make_unique<views::View>());
  auto* top = root->AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  auto* anchor = toolbar->AddChildView(std::make_unique<views::View>());
  widget->SetBounds(gfx::Rect(0, 0, 400, 300));
  widget->Show();
  NavigationSurfaceController controller(root, top, toolbar,
                                         u"Reveal navigation");

  views::BubbleDialogDelegate bubble(views::BubbleAnchor(anchor),
                                    views::BubbleBorder::TOP_LEFT);
  bubble.SetContentsView(std::make_unique<views::View>());
  std::unique_ptr<views::Widget> bubble_widget =
      views::BubbleDialogDelegate::CreateBubble(&bubble);
  bubble_widget->Show();
  controller.MouseMovedOutOfHost();
  ASSERT_EQ(1u, controller.observed_child_widget_count_for_testing());

  // The closing bubble is observed again after the controller dropped it in
  // OnWidgetDestroying, as a focus change during window teardown does while
  // the bubble is still a listed child.
  class LateUpdate : public views::WidgetObserver {
   public:
    LateUpdate(NavigationSurfaceController* controller, views::Widget* host)
        : controller_(controller), host_(host) {}
    void OnWidgetDestroyed(views::Widget* bubble) override {
      ++calls;
      static_cast<views::WidgetObserver*>(controller_.get())
          ->OnWidgetChildAdded(host_, bubble);
    }
    int calls = 0;

   private:
    raw_ptr<NavigationSurfaceController> controller_;
    raw_ptr<views::Widget> host_;
  } late_update(&controller, widget.get());
  bubble_widget->AddObserver(&late_update);

  bubble_widget->CloseNow();
  EXPECT_EQ(1, late_update.calls);
  bubble_widget->RemoveObserver(&late_update);
  bubble_widget.reset();
  EXPECT_EQ(0u, controller.observed_child_widget_count_for_testing());
  widget.reset();  // Window teardown must not touch the freed bubble.
}

// #106/#108: the pill replaces the notch at the same place: a seam of light
// with the page's badge below it, and a margin for their glow and shadow,
// which takes no events. The badge shows the page's lock and domain, and a
// warning for an insecure page; so do its accessible name and tooltip.
TEST_F(OmniboxNavigationSurfaceControllerTest,
       DomainPillShowsSeamAndBadgeWhereTheNotchWas) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  NavigationDomainPillView* const pill = controller.domain_pill_for_testing();
  ASSERT_TRUE(pill);

  const gfx::Rect card(100, 40, 800, 600);
  controller.Layout(card);
  // No page yet: the seam alone, centred at the card's top edge.
  const int seam_view_width =
      kDomainPillSeamWidth + 2 * kDomainPillShadowMargin;
  EXPECT_EQ(gfx::Rect(500 - seam_view_width / 2, 40, seam_view_width,
                      kDomainPillViewHeight),
            pill->bounds());
  EXPECT_TRUE(pill->GetVisible());
  EXPECT_FALSE(pill->has_badge());
  EXPECT_FLOAT_EQ(kDomainPillSeamHeight, pill->SeamBounds().height());
  EXPECT_FLOAT_EQ(kDomainPillSeamWidth, pill->SeamBounds().width());
  // The glow's margin below does not take the page's clicks. This view tree
  // has no widget, so the mask is asked directly.
  const auto hits = [pill](int y) {
    SkPath mask;
    return pill->GetHitTestMask(&mask) &&
           mask.contains(pill->width() / 2.0f, y);
  };
  EXPECT_TRUE(hits(kDomainPillTopInset + 2));
  EXPECT_FALSE(hits(pill->height() - 2));

  controller.SetPageIdentity(
      {.domain = u"ahoi.dev",
       .security = NavigationPageIdentity::Security::kSecure});
  controller.Layout(card);
  EXPECT_EQ(card.y(), pill->y());
  EXPECT_EQ(kDomainPillViewHeight, pill->height());
  EXPECT_GT(pill->width(), visual_style::kNavigationRevealNotchWidth);
  EXPECT_NEAR(card.CenterPoint().x(), pill->bounds().CenterPoint().x(), 1);
  // At rest seam and badge both show (lead, 22 Nov).
  EXPECT_TRUE(pill->has_badge());
  EXPECT_FLOAT_EQ(1.0f, pill->seam_layer()->opacity());
  EXPECT_FLOAT_EQ(1.0f, pill->domain_label_for_testing()->layer()->opacity());
  EXPECT_EQ(u"ahoi.dev", pill->domain_label_for_testing()->GetText());
  EXPECT_TRUE(pill->security_icon_for_testing()->GetVisible());
  EXPECT_GT(pill->BadgeBounds().y(), pill->SeamBounds().bottom());
  EXPECT_TRUE(hits(static_cast<int>(pill->BadgeBounds().CenterPoint().y())));
  const auto name = [pill]() {
    return pill->GetViewAccessibility().GetCachedName();
  };
  EXPECT_NE(std::u16string::npos, name().find(u"ahoi.dev"));
  EXPECT_EQ(name(), pill->GetRenderedTooltipText(gfx::Point()));

  controller.SetPageIdentity(
      {.domain = u"example.com",
       .security = NavigationPageIdentity::Security::kWarning});
  EXPECT_TRUE(pill->security_icon_for_testing()->GetVisible());
  EXPECT_TRUE(name().find(u"Not secure") != std::u16string::npos ||
              name().find(u"Nicht sicher") != std::u16string::npos)
      << name();
  controller.SetPageIdentity({.domain = u"settings"});
  EXPECT_FALSE(pill->security_icon_for_testing()->GetVisible());
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       DomainPillBadgeRestsAtSeventyPercentAfterFourIdleSeconds) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  NavigationDomainPillView* const pill = controller.domain_pill_for_testing();
  controller.SetPageIdentity({.domain = u"ahoi.dev"});
  views::View* const label = pill->domain_label_for_testing();
  EXPECT_FLOAT_EQ(1.0f, label->layer()->opacity());

  task_environment()->FastForwardBy(kDomainPillIdleDelay -
                                    base::Milliseconds(100));
  EXPECT_FALSE(pill->is_resting());
  task_environment()->FastForwardBy(base::Milliseconds(100) +
                                    kDomainPillDimDuration * 2);
  EXPECT_TRUE(pill->is_resting());
  EXPECT_NEAR(kDomainPillRestingOpacity, label->layer()->opacity(), 0.01f);
  // The seam keeps its light.
  EXPECT_FLOAT_EQ(1.0f, pill->seam_layer()->opacity());

  // Another site wakes it up again.
  controller.SetPageIdentity({.domain = u"example.com"});
  task_environment()->FastForwardBy(kDomainPillDimDuration * 2);
  EXPECT_FALSE(pill->is_resting());
  EXPECT_NEAR(1.0f, label->layer()->opacity(), 0.01f);
}

// #124 (user and lead, 22 Nov): the seam turns into the row in one motion,
// with no capsule stop on the way: each step of the reveal stretches it
// further towards the row and fades it more, while the badge is gone within
// the reveal's first 80 ms. Hiding brings the badge back in its last 80 ms.
TEST_F(OmniboxNavigationSurfaceControllerTest,
       DomainPillMorphsIntoTheRowWithoutAStop) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  controller.SetPageIdentity({.domain = u"ahoi.dev"});
  NavigationDomainPillView* const pill = controller.domain_pill_for_testing();
  const ui::Layer* const seam = pill->seam_layer();
  const gfx::RectF row(-250, 12, 720, 36);
  pill->SetMorphTarget(row);

  float last_scale = 1.0f;
  float last_opacity = 1.0f;
  for (int step = 1; step < 12; ++step) {
    const double visibility = step * kDomainPillMorphFadeEnd / 12;
    pill->SetMorphProgress(visibility, /*reduced_motion=*/false,
                           /*revealing=*/true);
    const float scale = seam->transform().To2dScale().x();
    EXPECT_GT(scale, last_scale) << visibility;
    EXPECT_LT(seam->opacity(), last_opacity) << visibility;
    EXPECT_FLOAT_EQ(1.0f, seam->transform().To2dScale().y());
    last_scale = scale;
    last_opacity = seam->opacity();
  }
  // Half way it is half as wide as the row and half gone.
  pill->SetMorphProgress(kDomainPillMorphFadeEnd / 2, false, true);
  EXPECT_NEAR(1.0f + (row.width() / kDomainPillSeamWidth - 1.0f) / 2,
              seam->transform().To2dScale().x(), 0.01f);
  EXPECT_NEAR(0.5f, seam->opacity(), 0.01f);
  // The badge keeps its shape while it fades, and is gone by 80 ms.
  EXPECT_TRUE(pill->layer()->transform().IsIdentity());
  EXPECT_GT(pill->badge_opacity(), 0.0f);
  pill->SetMorphProgress(kDomainPillBadgeRevealFadeEnd, false, true);
  EXPECT_FLOAT_EQ(0.0f, pill->badge_opacity());
  // At the fade's end the seam is gone and back at its own size.
  EXPECT_FLOAT_EQ(0.0f, seam->opacity());
  EXPECT_TRUE(seam->transform().IsIdentity());
  // Hiding: the seam comes back out of the row, the badge only at the end.
  pill->SetMorphProgress(kDomainPillMorphFadeEnd / 2, false, false);
  EXPECT_GT(seam->transform().To2dScale().x(), 1.0f);
  EXPECT_FLOAT_EQ(0.0f, pill->badge_opacity());
  pill->SetMorphProgress(kDomainPillBadgeHideFadeStart / 2, false, false);
  EXPECT_NEAR(0.5f, pill->badge_opacity(), 0.01f);
  pill->SetMorphProgress(0.0, false, false);
  EXPECT_FLOAT_EQ(1.0f, pill->badge_opacity());
  EXPECT_FLOAT_EQ(1.0f, seam->opacity());
  // A reveal that turns round mid-fade carries the badge on smoothly back
  // to full, without a jump (#124 review: "Deckkraftsprung bei Umkehr").
  pill->SetMorphProgress(0.0, false, true);
  pill->SetMorphProgress(kDomainPillBadgeRevealFadeEnd / 2, false, true);
  const float at_turn = pill->badge_opacity();
  ASSERT_GT(at_turn, 0.1f);
  ASSERT_LT(at_turn, 0.9f);
  pill->SetMorphProgress(kDomainPillBadgeRevealFadeEnd / 2 - 0.01, false,
                         false);
  EXPECT_NEAR(at_turn, pill->badge_opacity(), 0.05f);
  float last = pill->badge_opacity();
  for (double v = kDomainPillBadgeRevealFadeEnd / 2 - 0.02; v > 0; v -= 0.02) {
    pill->SetMorphProgress(v, false, false);
    EXPECT_GE(pill->badge_opacity(), last) << v;
    EXPECT_LT(pill->badge_opacity() - last, 0.1f) << v;
    last = pill->badge_opacity();
  }
  pill->SetMorphProgress(0.0, false, false);
  EXPECT_FLOAT_EQ(1.0f, pill->badge_opacity());
  // Reduced motion: both only fade.
  pill->SetMorphProgress(kDomainPillMorphFadeEnd / 2, true, true);
  EXPECT_TRUE(seam->transform().IsIdentity());
  EXPECT_NEAR(0.5f, seam->opacity(), 0.01f);
  EXPECT_NEAR(0.5f, pill->badge_opacity(), 0.01f);
}

TEST_F(OmniboxNavigationSurfaceControllerTest,
       DomainPillMorphsIntoTheRowAndClickFocusesTheAddressField) {
  views::View root;
  auto* top = root.AddChildView(std::make_unique<views::View>());
  auto* toolbar = top->AddChildView(std::make_unique<views::View>());
  NavigationSurfaceController controller(&root, top, toolbar,
                                         u"Reveal navigation");
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  NavigationDomainPillView* const pill = controller.domain_pill_for_testing();
  int focus_requests = 0;
  controller.SetFocusLocationCallback(base::BindRepeating(
      [](int* requests) { ++*requests; }, &focus_requests));

  // Hover: the row reveals and the seam stretches into it while it fades.
  pill->OnMouseEntered(ui::MouseEvent(
      ui::EventType::kMouseEntered, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE));
  pill->SetMorphTarget(gfx::RectF(-250, 12, 720, 36));
  pill->SetMorphProgress(0.25, /*reduced_motion=*/false, /*revealing=*/true);
  EXPECT_GT(pill->seam_layer()->transform().To2dScale().x(), 1.0f);
  EXPECT_LT(pill->seam_layer()->opacity(), 1.0f);
  task_environment()->FastForwardBy(base::Seconds(1));
  EXPECT_EQ(NavigationSurfaceState::State::kVisible,
            controller.state_for_testing());
  // The pointer is still on it: invisible, but it keeps the click.
  EXPECT_TRUE(pill->GetVisible());
  EXPECT_TRUE(pill->GetCanProcessEventsWithinSubtree());
  EXPECT_FLOAT_EQ(0.0f, pill->seam_layer()->opacity());
  EXPECT_FLOAT_EQ(0.0f, pill->badge_opacity());
  // Dissolved, the seam is back at its own size; the pill itself never
  // grows, so it keeps the seam's and badge's hit area.
  EXPECT_TRUE(pill->seam_layer()->transform().IsIdentity());
  EXPECT_TRUE(pill->layer()->transform().IsIdentity());

  // Reduced motion: no stretch, opacity only.
  pill->SetMorphProgress(0.25, /*reduced_motion=*/true, /*revealing=*/true);
  EXPECT_TRUE(pill->seam_layer()->transform().IsIdentity());

  views::test::ButtonTestApi(pill).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_EQ(1, focus_requests);
  // After the click the revealed row gets its events back.
  EXPECT_FALSE(pill->GetVisible());

  // So it does when the pointer leaves without a click.
  pill->OnMouseEntered(ui::MouseEvent(
      ui::EventType::kMouseEntered, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE));
  pill->OnMouseExited(ui::MouseEvent(
      ui::EventType::kMouseExited, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE));
  EXPECT_FALSE(pill->GetVisible());
}

TEST_F(NavigationSurfaceControllerTest,
       NativeBackgroundAndBorderAreNotReplacedByMaterialUpdates) {
  views::View root;
  views::View* const top_container =
      root.AddChildView(std::make_unique<views::View>());
  views::View* const toolbar =
      top_container->AddChildView(std::make_unique<views::View>());
  toolbar->SetBackground(views::CreateSolidBackground(ui::kColorSysSurface));
  toolbar->SetBorder(views::CreateEmptyBorder(3));
  const auto* const background = toolbar->background();
  const auto* const border = toolbar->GetBorder();
  int background_updates = 0;
  appearance::SurfaceAppearance last_surface;
  NavigationSurfaceController controller(
      &root, top_container, toolbar, u"Reveal navigation", nullptr,
      base::BindRepeating(
          [](int* updates, appearance::SurfaceAppearance* last,
             const appearance::SurfaceAppearance& surface) {
            ++*updates;
            *last = surface;
          },
          &background_updates, &last_surface));
  EXPECT_GT(background_updates, 0);
  EXPECT_EQ(background, toolbar->background());
  EXPECT_EQ(border, toolbar->GetBorder());
  EXPECT_FALSE(toolbar->layer()->fills_bounds_opaquely());
  EXPECT_EQ(gfx::RoundedCornersF(last_surface.corner_radius),
            toolbar->layer()->rounded_corner_radii());

  const int updates_before_layout = background_updates;
  controller.Layout(gfx::Rect(0, 0, 800, 600));
  EXPECT_GT(background_updates, updates_before_layout);
  EXPECT_EQ(background, toolbar->background());
  EXPECT_EQ(border, toolbar->GetBorder());

  // The full-screen lease no longer squares the row: it keeps the floating
  // look of the window (#113), rounded, with its material.
  const appearance::SurfaceAppearance window_surface = last_surface;
  controller.SetFullscreenActive(true);
  EXPECT_EQ(background, toolbar->background());
  EXPECT_EQ(border, toolbar->GetBorder());
  EXPECT_FALSE(toolbar->layer()->fills_bounds_opaquely());
  EXPECT_EQ(gfx::RoundedCornersF(window_surface.corner_radius),
            toolbar->layer()->rounded_corner_radii());
  EXPECT_EQ(window_surface.uses_glass(), last_surface.uses_glass());
  EXPECT_FLOAT_EQ(window_surface.opacity, last_surface.opacity);

  controller.SetFullscreenActive(false);
  EXPECT_EQ(background, toolbar->background());
  EXPECT_EQ(border, toolbar->GetBorder());
  EXPECT_GT(last_surface.corner_radius, 0);
  EXPECT_EQ(gfx::RoundedCornersF(last_surface.corner_radius),
            toolbar->layer()->rounded_corner_radii());
}

TEST_F(NavigationSurfaceControllerTest,
       RoundedSurfaceOutputMatchesPaintInGlassAndOpaqueFallback) {
  views::View surface_view;
  surface_view.SetBounds(0, 0, 220, 80);
  for (bool glass_enabled : {true, false}) {
    appearance::GlassPolicy policy;
    policy.enabled = glass_enabled;
    const auto surface = appearance::AppearanceResolver::Resolve(
        appearance::SurfaceRole::kFloatingNavigation, policy);
    appearance::ApplySurfaceAppearance(&surface_view, surface);

    ASSERT_TRUE(surface_view.layer());
    const gfx::RoundedCornersF expected_radii(surface.corner_radius);
    ASSERT_TRUE(surface_view.background()->GetRoundedCornerRadii());
    EXPECT_EQ(expected_radii,
              *surface_view.background()->GetRoundedCornerRadii());
    EXPECT_EQ(expected_radii, surface_view.layer()->rounded_corner_radii());
    EXPECT_TRUE(surface_view.layer()->is_fast_rounded_corner());
    EXPECT_FALSE(surface_view.layer()->fills_bounds_opaquely());
    EXPECT_FALSE(surface_view.layer()->GetMasksToBounds());
    EXPECT_FLOAT_EQ(glass_enabled ? surface.background_blur_sigma : 0.0f,
                    surface_view.layer()->background_blur());
    surface_view.SetSize(gfx::Size(140, 60));
    EXPECT_EQ(expected_radii, surface_view.layer()->rounded_corner_radii());
  }
}

// The glass blur ends at the rounded edge, so the shadow beside a corner is
// not cut into a square (owner report, 6 October 2026).
TEST_F(NavigationSurfaceControllerTest, GlassBlurIsClippedToTheRoundedRow) {
  ui::LayerNotDrawn layer;
  layer.SetBounds(gfx::Rect(0, 0, 600, 44));
  appearance::GlassPolicy policy;
  auto surface = appearance::AppearanceResolver::Resolve(
      appearance::SurfaceRole::kFloatingNavigation, policy);
  surface.mode = appearance::GlassMode::kGlass;
  surface.background_blur_sigma = 30.0f;
  surface.corner_radius = 14;
  appearance::ClipBackdropToRoundedBounds(&layer, surface);
  const std::optional<SkPath> bounds =
      ui::LayerTestApi(&layer).cc_layer()->backdrop_filter_bounds();
  ASSERT_TRUE(bounds.has_value());
  SkRRect rrect;
  ASSERT_TRUE(bounds->isRRect(&rrect));
  EXPECT_EQ(SkRect::MakeWH(600, 44), rrect.rect());
  EXPECT_FLOAT_EQ(14.0f, rrect.getSimpleRadii().x());

  // Fullscreen's square opaque surface returns to Chromium's default bounds.
  surface.mode = appearance::GlassMode::kOpaque;
  surface.corner_radius = 0;
  appearance::ClipBackdropToRoundedBounds(&layer, surface);
  const std::optional<SkPath> cleared =
      ui::LayerTestApi(&layer).cc_layer()->backdrop_filter_bounds();
  EXPECT_FALSE(cleared.has_value() && cleared->isRRect(nullptr));
}

TEST_F(NavigationSurfaceControllerTest,
       ReapplyingIdenticalLayerMaterialDoesNotRequestAnotherFrame) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* const view = widget->SetContentsView(std::make_unique<views::View>());
  view->SetPaintToLayer();
  widget->SetBounds(gfx::Rect(0, 0, 220, 80));
  widget->Show();
  auto* const compositor = widget->GetCompositor();
  ASSERT_TRUE(compositor);
  appearance::GlassPolicy policy;
  policy.enabled = false;
  auto surface = appearance::AppearanceResolver::Resolve(
      appearance::SurfaceRole::kFloatingNavigation, policy);

  for (int radius : {14, 0}) {
    surface.corner_radius = radius;
    appearance::ApplySurfaceLayerAppearance(view->layer(), surface);
    ui::DrawWaiterForTest::WaitForCommit(compositor);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return !compositor->host_for_testing()->CommitRequested(); }));
    EXPECT_EQ(radius != 0, view->layer()->is_fast_rounded_corner());
    for (int repeated_layout = 0; repeated_layout < 4; ++repeated_layout) {
      appearance::ApplySurfaceLayerAppearance(view->layer(), surface);
      EXPECT_FALSE(compositor->host_for_testing()->CommitRequested());
    }
  }
}

TEST_F(NavigationSurfaceControllerTest,
       CallerOwnedCornersAndClipSurviveMaterialChangesAndClear) {
  views::View surface_view;
  surface_view.SetPaintToLayer();
  const gfx::Rect clip(1, 2, 130, 60);
  gfx::Transform transform;
  transform.Translate(7, 3);
  surface_view.layer()->SetTransform(transform);
  surface_view.layer()->SetMasksToBounds(true);
  surface_view.layer()->SetClipRect(clip);
  const auto surface = appearance::AppearanceResolver::Resolve(
      appearance::SurfaceRole::kSidebar, {});

  // The parent decides square docked vs rounded floating geometry, not the
  // sidebar's material role. Policy changes must not undo either decision.
  for (int corner_radius : {0, 14}) {
    const gfx::RoundedCornersF caller_radii(corner_radius);
    surface_view.layer()->SetRoundedCornerRadius(caller_radii);
    surface_view.layer()->SetIsFastRoundedCorner(corner_radius > 0);
    appearance::ApplySurfaceAppearance(
        &surface_view, surface, appearance::SurfaceCornerOwnership::kCaller);
    EXPECT_EQ(caller_radii, surface_view.layer()->rounded_corner_radii());
    EXPECT_EQ(corner_radius > 0,
              surface_view.layer()->is_fast_rounded_corner());
    appearance::ClearSurfaceBackgroundAppearance(
        &surface_view, appearance::SurfaceCornerOwnership::kCaller);
    EXPECT_EQ(caller_radii, surface_view.layer()->rounded_corner_radii());
    EXPECT_EQ(transform, surface_view.layer()->transform());
    EXPECT_EQ(clip, surface_view.layer()->clip_rect());
    EXPECT_TRUE(surface_view.layer()->GetMasksToBounds());
  }
}

TEST_F(NavigationSurfaceControllerTest,
       MovingSurfaceToDialogClientClearsOnlyOwnedMaterialProperties) {
  views::View former_host;
  former_host.SetBorder(views::CreateEmptyBorder(4));
  const auto* const border = former_host.GetBorder();
  const auto surface = appearance::AppearanceResolver::Resolve(
      appearance::SurfaceRole::kCommandBar, {});
  appearance::ApplySurfaceBackgroundAppearance(&former_host, surface);
  gfx::Transform transform;
  transform.Translate(5, 9);
  former_host.layer()->SetTransform(transform);
  const gfx::Rect clip(2, 3, 80, 30);
  former_host.layer()->SetClipRect(clip);

  appearance::ClearSurfaceBackgroundAppearance(&former_host);
  EXPECT_EQ(nullptr, former_host.background());
  EXPECT_EQ(border, former_host.GetBorder());
  EXPECT_TRUE(former_host.layer()->rounded_corner_radii().IsEmpty());
  EXPECT_FALSE(former_host.layer()->is_fast_rounded_corner());
  EXPECT_FALSE(former_host.layer()->fills_bounds_opaquely());
  EXPECT_FLOAT_EQ(0.0f, former_host.layer()->background_blur());
  EXPECT_EQ(transform, former_host.layer()->transform());
  EXPECT_EQ(clip, former_host.layer()->clip_rect());
}

}  // namespace
}  // namespace ahoi
