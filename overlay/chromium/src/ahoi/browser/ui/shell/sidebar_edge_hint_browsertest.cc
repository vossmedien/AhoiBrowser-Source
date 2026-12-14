// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #106 phase 2: the hidden sidebar's edge hint ("Lichtkante") at rest,
// on approach and under the revealed card, and the pin action of a revealed
// private sidebar.

#include <string>
#include <string_view>

#include "ahoi/browser/ui/sidebar/sidebar_edge_hint_style.h"
#include "ahoi/browser/ui/sidebar/sidebar_edge_reveal_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace {

using Mode = ahoi::sidebar::SidebarPresentationMode;

views::View* FindEdgeHint(BrowserView* browser_view) {
  for (views::View* child : browser_view->children()) {
    if (std::string_view(child->GetClassName()) == "SidebarEdgeRevealView") {
      return child;
    }
  }
  return nullptr;
}

views::Button* FindButtonNamed(views::View* root,
                               std::u16string_view german,
                               std::u16string_view english) {
  if (auto* button = views::AsViewClass<views::Button>(root)) {
    const std::u16string tooltip = button->GetTooltipText();
    if (tooltip == german || tooltip == english) {
      return button;
    }
  }
  for (views::View* child : root->children()) {
    if (views::Button* button = FindButtonNamed(child, german, english)) {
      return button;
    }
  }
  return nullptr;
}

}  // namespace

class AhoiSidebarEdgeHintBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {
 protected:
  void HideSidebar(BrowserWindowInterface* target) {
    BrowserView* const view = BrowserView::GetBrowserViewForBrowser(target);
    ASSERT_TRUE(view->IsAhoiBrowserSurface());
    ASSERT_TRUE(view->SetAhoiSidebarPresentationMode(Mode::kHidden));
    VerticalTabStripRegionView* const region =
        view->vertical_tab_strip_region_view_for_testing();
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return !region->ahoi_sidebar_tree_view()->GetVisible(); }));
  }
};

// At rest the line is clearly there: 3 pt at the window edge, 42 % of the
// window's height, 85 % opaque, in a tone that holds on white and black.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeHintBrowserTest,
                       RestsVisiblyAndBrightensOnApproach) {
  BrowserView* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_NO_FATAL_FAILURE(HideSidebar(browser()));
  views::View* const hint = FindEdgeHint(view);
  ASSERT_TRUE(hint);
  ASSERT_TRUE(hint->GetVisible());
  EXPECT_EQ(0, hint->x());

  auto state = ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint);
  EXPECT_TRUE(state.monitoring_pointer);
  EXPECT_FALSE(state.approaching);
  EXPECT_FLOAT_EQ(ahoi::sidebar::kEdgeHintRestOpacity, state.opacity);
  EXPECT_EQ(0, state.line.x());
  EXPECT_EQ(ahoi::sidebar::kEdgeHintLineWidth, state.line.width());
  EXPECT_NEAR(hint->height() * ahoi::sidebar::kEdgeHintRestHeightFraction,
              state.line.height(), 1.0f);
  EXPECT_NE(SK_ColorTRANSPARENT, state.color);

  // 20 pt from the edge: brighter and stretched to the full height.
  const gfx::Rect hint_on_screen = hint->GetBoundsInScreen();
  ahoi::sidebar::UpdateSidebarEdgeHintPointer(
      hint, hint_on_screen.origin() + gfx::Vector2d(20, 200));
  state = ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint);
  EXPECT_TRUE(state.approaching);
  EXPECT_FLOAT_EQ(ahoi::sidebar::kEdgeHintApproachOpacity, state.opacity);
  EXPECT_NEAR(hint->height(), state.line.height(), 1.0f);

  // Farther than 24 pt: back to rest.
  ahoi::sidebar::UpdateSidebarEdgeHintPointer(
      hint, hint_on_screen.origin() + gfx::Vector2d(40, 200));
  state = ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint);
  EXPECT_FALSE(state.approaching);
  EXPECT_FLOAT_EQ(ahoi::sidebar::kEdgeHintRestOpacity, state.opacity);
}

// The revealed card covers the edge: the line fades out and returns with the
// card's retreat.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeHintBrowserTest,
                       FadesUnderTheRevealedCard) {
  BrowserView* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_NO_FATAL_FAILURE(HideSidebar(browser()));
  views::View* const hint = FindEdgeHint(view);
  ASSERT_TRUE(hint);
  VerticalTabStripRegionView* const region =
      view->vertical_tab_strip_region_view_for_testing();

  region->SetAhoiSidebarEdgeRevealed(true);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).card_shown;
  }));
  EXPECT_FLOAT_EQ(0.0f,
                  ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).opacity);
  // No approach glow while the card is there.
  ahoi::sidebar::UpdateSidebarEdgeHintPointer(
      hint, hint->GetBoundsInScreen().origin() + gfx::Vector2d(3, 100));
  EXPECT_FALSE(
      ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).approaching);

  region->SetAhoiSidebarEdgeRevealed(false);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).card_shown;
  }));
  EXPECT_FLOAT_EQ(ahoi::sidebar::kEdgeHintRestOpacity,
                  ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).opacity);

  // A pinned sidebar needs no hint.
  ASSERT_TRUE(view->SetAhoiSidebarPresentationMode(Mode::kDocked));
  ASSERT_TRUE(base::test::RunUntil([&]() { return !hint->GetVisible(); }));
  EXPECT_FALSE(
      ahoi::sidebar::GetSidebarEdgeHintStateForTesting(hint).monitoring_pointer);
}

// Phase 1 left the private window's header action named "hide" while its
// hidden sidebar is revealed, although it pins the sidebar there.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeHintBrowserTest,
                       RevealedPrivateSidebarOffersToPin) {
  BrowserWindowInterface* const incognito = CreateIncognitoBrowser();
  BrowserView* const view = BrowserView::GetBrowserViewForBrowser(incognito);
  if (!view->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi surface in this private window";
  }
  VerticalTabStripRegionView* const region =
      view->vertical_tab_strip_region_view_for_testing();
  views::View* const sidebar = region->ahoi_sidebar_tree_view();
  ASSERT_TRUE(sidebar);
  EXPECT_FALSE(
      FindButtonNamed(sidebar, u"Seitenleiste anheften", u"Pin sidebar"));

  ASSERT_NO_FATAL_FAILURE(HideSidebar(incognito));
  region->SetAhoiSidebarEdgeRevealed(true);
  ASSERT_TRUE(base::test::RunUntil([&]() { return sidebar->GetVisible(); }));
  views::Button* const pin =
      FindButtonNamed(sidebar, u"Seitenleiste anheften", u"Pin sidebar");
  EXPECT_TRUE(pin);
}
