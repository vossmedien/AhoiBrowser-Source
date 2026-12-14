// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <vector>

#include "ahoi/browser/ui/split_drop/split_drop_overlay_view.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.h"
#include "chrome/browser/ui/views/interaction/browser_elements_views.h"
#include "chrome/test/base/ui_test_utils.h"
#include "chrome/test/interaction/interactive_browser_test.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/test/ui_controls.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi::split_drop {
namespace {

SplitDropOverlayView* FindSplitDropOverlay(MultiContentsView* view) {
  for (views::View* child : view->children()) {
    if (auto* overlay = views::AsViewClass<SplitDropOverlayView>(child)) {
      return overlay;
    }
  }
  return nullptr;
}

class SplitPaneInteractiveUiTest : public InteractiveBrowserTest {
 public:
  SplitPaneInteractiveUiTest() {
    scoped_feature_list_.InitAndEnableFeature(tabs::kSplitViewHorizontal);
  }

 protected:
  // A laid-out side-by-side split of two new-tab panes, with the native
  // views a real pointer drag starts from and drops onto.
  struct TwoPaneSplit {
    // SplitTabId has no default value; set by CreateTwoPaneSplit().
    std::optional<split_tabs::SplitTabId> split_id;
    std::vector<tabs::TabInterface*> panes;
    std::vector<content::WebContents*> contents;
    raw_ptr<MultiContentsView> multi_contents_view = nullptr;
    raw_ptr<SplitDropOverlayView> overlay = nullptr;
  };

  void CreateTwoPaneSplit(TwoPaneSplit& split) {
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
    ASSERT_EQ(2, tab_strip_model->count());
    split.split_id = tab_strip_model->AddToNewSplit(
        {0},
        split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
        split_tabs::SplitTabCreatedSource::kToolbarButton);
    split.panes = tab_strip_model->GetSplitData(*split.split_id)->ListTabs();
    ASSERT_EQ(2u, split.panes.size());
    for (tabs::TabInterface* pane : split.panes) {
      ASSERT_TRUE(pane->GetContents());
      split.contents.push_back(pane->GetContents());
    }
    ASSERT_NE(split.contents[0], split.contents[1]);

    BrowserView* const browser_view =
        BrowserView::GetBrowserViewForBrowser(browser());
    ASSERT_TRUE(browser_view);
    browser_view->GetWidget()->LayoutRootViewIfNecessary();
    split.multi_contents_view = browser_view->multi_contents_view();
    ASSERT_TRUE(split.multi_contents_view);
    ASSERT_TRUE(split.multi_contents_view->IsInSplitView());
    ASSERT_EQ(2u, split.multi_contents_view->GetVisiblePaneCount());
    const auto& containers =
        split.multi_contents_view->contents_container_views();
    ASSERT_GE(containers.size(), 2u);
    for (size_t i = 0; i < 2; ++i) {
      ASSERT_EQ(split.contents[i],
                containers[i]->contents_view()->web_contents());
      ASSERT_TRUE(containers[i]->GetVisible());
      ASSERT_FALSE(containers[i]->GetBoundsInScreen().IsEmpty());
      MultiContentsViewMiniToolbar* const toolbar =
          split.multi_contents_view->mini_toolbar_for_testing(i);
      ASSERT_TRUE(toolbar);
      ASSERT_TRUE(toolbar->GetVisible());
      ASSERT_TRUE(toolbar->drag_handle_for_testing());
    }
    split.overlay = FindSplitDropOverlay(split.multi_contents_view);
    ASSERT_TRUE(split.overlay);
    ASSERT_FALSE(split.overlay->GetVisible());
  }

  // Screen centre of the ⋮⋮ grip in the mini toolbar of `pane_index`.
  static gfx::Point GripCenter(const TwoPaneSplit& split, size_t pane_index) {
    return split.multi_contents_view->mini_toolbar_for_testing(pane_index)
        ->drag_handle_for_testing()
        ->GetBoundsInScreen()
        .CenterPoint();
  }

  static gfx::Rect PaneBounds(const TwoPaneSplit& split, size_t pane_index) {
    return split.multi_contents_view->contents_container_views()[pane_index]
        ->GetBoundsInScreen();
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(SplitPaneInteractiveUiTest,
                       NativePaneHandleDropReordersIntoBottomZoneAtomically) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, original_panes.size());
  content::WebContents* const first_contents = original_panes[0]->GetContents();
  content::WebContents* const second_contents =
      original_panes[1]->GetContents();
  ASSERT_TRUE(first_contents);
  ASSERT_TRUE(second_contents);
  ASSERT_NE(first_contents, second_contents);

  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  browser_view->GetWidget()->LayoutRootViewIfNecessary();
  MultiContentsView* const multi_contents_view =
      browser_view->multi_contents_view();
  ASSERT_TRUE(multi_contents_view);
  ASSERT_TRUE(multi_contents_view->IsInSplitView());
  ASSERT_EQ(2u, multi_contents_view->GetVisiblePaneCount());

  MultiContentsViewMiniToolbar* const source_toolbar =
      multi_contents_view->mini_toolbar_for_testing(0);
  ASSERT_TRUE(source_toolbar);
  views::View* const source_handle = source_toolbar->drag_handle_for_testing();
  ASSERT_TRUE(source_handle);
  ASSERT_TRUE(source_handle->GetVisible());
  ASSERT_FALSE(source_handle->GetBoundsInScreen().IsEmpty());

  const auto& containers = multi_contents_view->contents_container_views();
  ASSERT_GE(containers.size(), 2u);
  ASSERT_EQ(first_contents, containers[0]->contents_view()->web_contents());
  ASSERT_EQ(second_contents, containers[1]->contents_view()->web_contents());
  ASSERT_TRUE(containers[1]->GetVisible());
  const gfx::Rect target_bounds = containers[1]->GetBoundsInScreen();
  ASSERT_FALSE(target_bounds.IsEmpty());

  SplitDropOverlayView* const overlay =
      FindSplitDropOverlay(multi_contents_view);
  ASSERT_TRUE(overlay);
  ASSERT_FALSE(overlay->GetVisible());

  const gfx::Point source_point =
      source_handle->GetBoundsInScreen().CenterPoint();
  const gfx::Point threshold_point = source_point + gfx::Vector2d(12, 0);
  const gfx::Point target_point =
      target_bounds.bottom_center() - gfx::Vector2d(0, 8);
  const std::vector<tabs::TabInterface*> expected_panes = {original_panes[1],
                                                           original_panes[0]};

  ASSERT_TRUE(RunTestSequence(
      ActivateSurface(kBrowserViewElementId), MoveMouseTo(source_point),
      ClickMouse(ui_controls::LEFT, /*release=*/false),
      MoveMouseTo(threshold_point), MoveMouseTo(target_point),
      PollUntil(
          [&]() {
            const std::optional<DropIntent>& intent =
                overlay->intent_for_testing();
            return overlay->GetVisible() && intent.has_value() &&
                   intent->zone == DropZone::kBottom &&
                   intent->action == DropAction::kReorderInSplit &&
                   intent->target_pane_index == 1u &&
                   intent->layout == split_tabs::SplitTabLayout::kStacked;
          },
          "Wait for the bottom split-drop overlay"),
      ReleaseMouse(),
      PollUntil(
          [&]() {
            const split_tabs::SplitTabData* const split_data =
                tab_strip_model->GetSplitData(split_id);
            return split_data && split_data->visual_data() &&
                   split_data->visual_data()->split_layout() ==
                       split_tabs::SplitTabLayout::kStacked &&
                   split_data->visual_data()->arrangement() ==
                       split_tabs::SplitTabArrangement::kLinear &&
                   split_data->ListTabs() == expected_panes &&
                   tab_strip_model->GetActiveTab() == original_panes[0] &&
                   containers[0]->contents_view()->web_contents() ==
                       second_contents &&
                   containers[1]->contents_view()->web_contents() ==
                       first_contents &&
                   !overlay->GetVisible() &&
                   !overlay->intent_for_testing().has_value();
          },
          "Wait for the native split-drop transaction to complete"),
      Do([&]() {
        const split_tabs::SplitTabData* const split_data =
            tab_strip_model->GetSplitData(split_id);
        ASSERT_TRUE(split_data);
        ASSERT_TRUE(split_data->visual_data());
        EXPECT_EQ(2, tab_strip_model->count());
        EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
                  split_data->visual_data()->split_layout());
        EXPECT_EQ(split_tabs::SplitTabArrangement::kLinear,
                  split_data->visual_data()->arrangement());
        EXPECT_EQ(expected_panes, split_data->ListTabs());
        for (tabs::TabInterface* pane : original_panes) {
          ASSERT_TRUE(pane->GetSplit().has_value());
          EXPECT_EQ(split_id, *pane->GetSplit());
        }
        EXPECT_EQ(original_panes[0], tab_strip_model->GetActiveTab());
        EXPECT_EQ(first_contents, original_panes[0]->GetContents());
        EXPECT_EQ(second_contents, original_panes[1]->GetContents());
        EXPECT_EQ(first_contents, tab_strip_model->GetActiveWebContents());
        EXPECT_EQ(second_contents,
                  containers[0]->contents_view()->web_contents());
        EXPECT_EQ(first_contents,
                  containers[1]->contents_view()->web_contents());
        EXPECT_FALSE(overlay->GetVisible());
        EXPECT_FALSE(overlay->intent_for_testing().has_value());
      })));
}

// Dragging the first pane's grip onto the trailing edge of the second pane
// swaps the pane order and keeps the side-by-side layout.
IN_PROC_BROWSER_TEST_F(SplitPaneInteractiveUiTest,
                       PaneGripDropOnTrailingEdgeSwapsPaneOrder) {
  TwoPaneSplit split;
  ASSERT_NO_FATAL_FAILURE(CreateTwoPaneSplit(split));
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  const auto& containers =
      split.multi_contents_view->contents_container_views();
  const gfx::Point source_point = GripCenter(split, 0);
  const gfx::Point target_point =
      PaneBounds(split, 1).right_center() - gfx::Vector2d(8, 0);
  const std::vector<tabs::TabInterface*> expected_panes = {split.panes[1],
                                                           split.panes[0]};

  ASSERT_TRUE(RunTestSequence(
      ActivateSurface(kBrowserViewElementId), MoveMouseTo(source_point),
      ClickMouse(ui_controls::LEFT, /*release=*/false),
      MoveMouseTo(source_point + gfx::Vector2d(12, 0)),
      MoveMouseTo(target_point),
      PollUntil(
          [&]() {
            const std::optional<DropIntent>& intent =
                split.overlay->intent_for_testing();
            return split.overlay->GetVisible() && intent.has_value() &&
                   intent->zone == DropZone::kRight &&
                   intent->action == DropAction::kReorderInSplit &&
                   intent->target_pane_index == 1u &&
                   intent->layout == split_tabs::SplitTabLayout::kSideBySide;
          },
          "Wait for the trailing-edge reorder preview"),
      ReleaseMouse(),
      PollUntil(
          [&]() {
            return tab_strip_model->ContainsSplit(*split.split_id) &&
                   tab_strip_model->GetSplitData(*split.split_id)->ListTabs() ==
                       expected_panes &&
                   containers[0]->contents_view()->web_contents() ==
                       split.contents[1] &&
                   !split.overlay->GetVisible();
          },
          "Wait for the swapped pane order"),
      Do([&]() {
        ASSERT_TRUE(tab_strip_model->ContainsSplit(*split.split_id));
        const split_tabs::SplitTabData* const split_data =
            tab_strip_model->GetSplitData(*split.split_id);
        ASSERT_TRUE(split_data->visual_data());
        EXPECT_EQ(2, tab_strip_model->count());
        EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide,
                  split_data->visual_data()->split_layout());
        EXPECT_EQ(expected_panes, split_data->ListTabs());
        EXPECT_EQ(split.panes[0], tab_strip_model->GetActiveTab());
        EXPECT_EQ(split.contents[0], split.panes[0]->GetContents());
        EXPECT_EQ(split.contents[1], split.panes[1]->GetContents());
        EXPECT_EQ(split.contents[1],
                  containers[0]->contents_view()->web_contents());
        EXPECT_EQ(split.contents[0],
                  containers[1]->contents_view()->web_contents());
        EXPECT_FALSE(split.overlay->intent_for_testing().has_value());
      })));
}

// Dragging a pane's grip onto its own outer edge pulls that tab out of the
// split; both tabs and their WebContents survive as ordinary tabs.
IN_PROC_BROWSER_TEST_F(SplitPaneInteractiveUiTest,
                       PaneGripDropOnOwnOuterEdgeDetachesFromSplit) {
  TwoPaneSplit split;
  ASSERT_NO_FATAL_FAILURE(CreateTwoPaneSplit(split));
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  const gfx::Point source_point = GripCenter(split, 0);
  const gfx::Point target_point =
      PaneBounds(split, 0).left_center() + gfx::Vector2d(8, 0);

  ASSERT_TRUE(RunTestSequence(
      ActivateSurface(kBrowserViewElementId), MoveMouseTo(source_point),
      ClickMouse(ui_controls::LEFT, /*release=*/false),
      MoveMouseTo(source_point - gfx::Vector2d(12, 0)),
      MoveMouseTo(target_point),
      PollUntil(
          [&]() {
            const std::optional<DropIntent>& intent =
                split.overlay->intent_for_testing();
            return split.overlay->GetVisible() && intent.has_value() &&
                   intent->zone == DropZone::kLeft &&
                   intent->action == DropAction::kDetachFromSplit &&
                   intent->target_pane_index == 0u;
          },
          "Wait for the outer-edge detach preview"),
      ReleaseMouse(),
      PollUntil(
          [&]() {
            return !split.panes[0]->GetSplit().has_value() &&
                   !split.overlay->GetVisible();
          },
          "Wait for the pane to leave the split"),
      Do([&]() {
        EXPECT_EQ(2, tab_strip_model->count());
        EXPECT_FALSE(split.panes[0]->GetSplit().has_value());
        EXPECT_FALSE(split.panes[1]->GetSplit().has_value());
        EXPECT_EQ(split.panes[0], tab_strip_model->GetActiveTab());
        EXPECT_EQ(split.contents[0], split.panes[0]->GetContents());
        EXPECT_EQ(split.contents[1], split.panes[1]->GetContents());
        EXPECT_FALSE(split.multi_contents_view->IsInSplitView());
        EXPECT_FALSE(split.overlay->intent_for_testing().has_value());
      })));
}

IN_PROC_BROWSER_TEST_F(SplitPaneInteractiveUiTest,
                       PaneSelectionTargetsOmniboxNavigation) {
  DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSelectedPaneContents);
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL first_url = embedded_test_server()->GetURL("/title1.html");
  const GURL second_url = embedded_test_server()->GetURL("/title2.html");
  const GURL replacement_url =
      embedded_test_server()->GetURL("/simple.html?active-pane");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), first_url));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), second_url));

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, panes.size());
  content::WebContents* const first_contents = panes[0]->GetContents();
  content::WebContents* const second_contents = panes[1]->GetContents();
  ASSERT_TRUE(first_contents);
  ASSERT_TRUE(second_contents);
  ASSERT_NE(first_contents, second_contents);
  ASSERT_EQ(first_url, first_contents->GetLastCommittedURL());
  ASSERT_EQ(second_url, second_contents->GetLastCommittedURL());

  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  browser_view->GetWidget()->LayoutRootViewIfNecessary();
  MultiContentsView* const multi_contents_view =
      browser_view->multi_contents_view();
  ASSERT_TRUE(multi_contents_view);

  MultiContentsViewMiniToolbar* const first_toolbar =
      multi_contents_view->mini_toolbar_for_testing(0);
  MultiContentsViewMiniToolbar* const second_toolbar =
      multi_contents_view->mini_toolbar_for_testing(1);
  ASSERT_TRUE(first_toolbar);
  ASSERT_TRUE(second_toolbar);
  views::View* const first_handle = first_toolbar->drag_handle_for_testing();
  ASSERT_TRUE(first_handle);
  ASSERT_TRUE(first_toolbar->active_indicator_for_testing());
  ASSERT_TRUE(second_toolbar->active_indicator_for_testing());
  const auto& containers = multi_contents_view->contents_container_views();
  ASSERT_GE(containers.size(), 2u);
  ASSERT_EQ(first_contents, containers[0]->contents_view()->web_contents());
  ASSERT_EQ(second_contents, containers[1]->contents_view()->web_contents());
  ASSERT_EQ(panes[1], tab_strip_model->GetActiveTab());
  ASSERT_EQ(second_contents, tab_strip_model->GetActiveWebContents());
  ASSERT_FALSE(first_toolbar->active_indicator_for_testing()->GetVisible());
  ASSERT_TRUE(second_toolbar->active_indicator_for_testing()->GetVisible());

  ASSERT_TRUE(RunTestSequence(
      ActivateSurface(kBrowserViewElementId),
      MoveMouseTo(first_handle->GetBoundsInScreen().CenterPoint()),
      ClickMouse(),
      PollUntil(
          [&]() {
            return tab_strip_model->GetActiveTab() == panes[0] &&
                   tab_strip_model->GetActiveWebContents() == first_contents &&
                   first_toolbar->active_indicator_for_testing()
                       ->GetVisible() &&
                   !second_toolbar->active_indicator_for_testing()
                        ->GetVisible();
          },
          "Wait for pane selection to bind the omnibox target"),
      Do([&]() {
        EXPECT_EQ(panes[0], tab_strip_model->GetActiveTab());
        EXPECT_EQ(first_contents, tab_strip_model->GetActiveWebContents());
        EXPECT_TRUE(
            first_toolbar->active_indicator_for_testing()->GetVisible());
        EXPECT_FALSE(
            second_toolbar->active_indicator_for_testing()->GetVisible());
        // Contract, not an upstream leftover: the master goal ("Echte Split
        // Views mit zwei bis vier Live-Panes", focus and security rules)
        // requires every pane's mini toolbar to show its shortened URL
        // permanently, with a non-color-only active indicator, so the omnibox
        // target is unambiguous. Upstream hides the toolbar while a pane is
        // highlighted because the thickened highlight outline then covers that
        // area; the Ahoi surface draws its own separators and hides the
        // outline, so this expectation stays "visible" on Ahoi and the
        // unhighlighted upstream behaviour applies everywhere else.
        if (browser_view->IsAhoiBrowserSurface()) {
          first_toolbar->UpdateState(/*is_active=*/true,
                                     /*is_highlighted=*/true);
          EXPECT_TRUE(first_toolbar->GetVisible());
          first_toolbar->UpdateState(/*is_active=*/true,
                                     /*is_highlighted=*/false);
        }
      }),
      InstrumentTab(kSelectedPaneContents),
      // Ahoi's floating navigation keeps the toolbar hidden until an omnibox
      // focus request reveals it, so FocusElement() alone would wait for an
      // element that is intentionally not shown. Use the browser's
      // focus-location command, which takes that reveal path.
      Do([&]() { chrome::FocusLocationBar(browser()); }),
      WaitForShow(kOmniboxElementId),
      // The same contract on the real journey: while the omnibox holds the
      // selected pane's navigation target, that pane keeps its URL and its
      // active indicator instead of losing them to the highlight state.
      Do([&]() {
        if (browser_view->IsAhoiBrowserSurface()) {
          EXPECT_TRUE(first_toolbar->GetVisible());
          EXPECT_TRUE(
              first_toolbar->active_indicator_for_testing()->GetVisible());
        }
      }),
      FocusElement(kOmniboxElementId),
      EnterText(kOmniboxElementId, base::UTF8ToUTF16(replacement_url.spec())),
      Confirm(kOmniboxElementId),
      WaitForWebContentsNavigation(kSelectedPaneContents, replacement_url),
      Do([&]() {
        EXPECT_EQ(first_contents, panes[0]->GetContents());
        EXPECT_EQ(second_contents, panes[1]->GetContents());
        EXPECT_EQ(replacement_url, first_contents->GetLastCommittedURL());
        EXPECT_EQ(second_url, second_contents->GetLastCommittedURL());
        EXPECT_EQ(panes[0], tab_strip_model->GetActiveTab());
        EXPECT_EQ(first_contents, tab_strip_model->GetActiveWebContents());
        EXPECT_EQ(first_contents,
                  containers[0]->contents_view()->web_contents());
        EXPECT_EQ(second_contents,
                  containers[1]->contents_view()->web_contents());
      })));
}

}  // namespace
}  // namespace ahoi::split_drop
