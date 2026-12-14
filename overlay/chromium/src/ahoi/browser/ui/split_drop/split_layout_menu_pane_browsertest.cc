// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/split_layout_menu_browser_test_base.h"

namespace ahoi::split_drop {
namespace {

// gtest requires every test in a suite to share one fixture class. The base
// fixture lives in an anonymous namespace, so each translation unit gets its
// own copy; this file therefore uses a distinct suite name.
class SplitLayoutMenuPaneBrowserTest : public SplitLayoutMenuBrowserTest {};

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       DragExtractionRejectsUnsplitSourceWithoutMutation) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(3, tab_strip_model->count());
  tabs::TabInterface* const unsplit_tab = tab_strip_model->GetTabAtIndex(1);
  ASSERT_TRUE(unsplit_tab);
  ASSERT_FALSE(unsplit_tab->IsSplit());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  ASSERT_FALSE(unsplit_tab->IsSplit());

  std::vector<tabs::TabInterface*> original_tabs;
  std::vector<content::WebContents*> original_contents;
  for (int index = 0; index < tab_strip_model->count(); ++index) {
    tabs::TabInterface* const tab = tab_strip_model->GetTabAtIndex(index);
    original_tabs.push_back(tab);
    original_contents.push_back(tab->GetContents());
  }
  tabs::TabInterface* const original_active = tab_strip_model->GetActiveTab();
  const std::vector<tabs::TabInterface*> original_panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  const split_tabs::SplitTabVisualData original_visual_data =
      *tab_strip_model->GetSplitData(split_id)->visual_data();

  EXPECT_FALSE(
      sidebar::ExtractTabFromSplitPreservingRemainder(nullptr, unsplit_tab));
  EXPECT_FALSE(sidebar::ExtractTabFromSplitPreservingRemainder(tab_strip_model,
                                                               nullptr));
  EXPECT_FALSE(sidebar::ExtractTabFromSplitPreservingRemainder(tab_strip_model,
                                                               unsplit_tab));

  ASSERT_EQ(static_cast<int>(original_tabs.size()), tab_strip_model->count());
  for (size_t index = 0; index < original_tabs.size(); ++index) {
    EXPECT_EQ(original_tabs[index],
              tab_strip_model->GetTabAtIndex(static_cast<int>(index)));
    EXPECT_EQ(original_contents[index], original_tabs[index]->GetContents());
  }
  EXPECT_EQ(original_active, tab_strip_model->GetActiveTab());
  ASSERT_TRUE(tab_strip_model->ContainsSplit(split_id));
  EXPECT_EQ(original_panes,
            tab_strip_model->GetSplitData(split_id)->ListTabs());
  EXPECT_EQ(original_visual_data,
            *tab_strip_model->GetSplitData(split_id)->visual_data());
  EXPECT_FALSE(unsplit_tab->IsSplit());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       RuntimePaneDropDoesNotRequireSidebarSource) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, original.size());

  ui::OSExchangeData data;
  drag::WriteRuntimeSidebarTabDragPayload(
      &data, original[0]->GetHandle().raw_value(), u"Pane");
  SplitDropController controller(tab_strip_model,
                                 /*browser_sidebar_host=*/nullptr,
                                 /*overlay_view=*/nullptr);
  EXPECT_TRUE(controller.CanDrop(data));

  const std::vector<SplitDropPane> panes = {
      {.pane_index = 0,
       .bounds = gfx::Rect(0, 0, 200, 300),
       .web_contents = original[0]->GetContents()},
      {.pane_index = 1,
       .bounds = gfx::Rect(200, 0, 200, 300),
       .web_contents = original[1]->GetContents()},
  };
  EXPECT_FALSE(controller.PerformDrop(data, gfx::Point(300, 298), panes));
  ASSERT_TRUE(
      controller.UpdateDrag(data, gfx::Point(300, 298), panes).has_value());
  ASSERT_TRUE(controller.PerformDrop(data, gfx::Point(300, 298), panes));

  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(split_id);
  ASSERT_TRUE(split_data);
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            split_data->visual_data()->split_layout());
  EXPECT_EQ((std::vector<tabs::TabInterface*>{original[1], original[0]}),
            split_data->ListTabs());
  EXPECT_EQ(original[0], tab_strip_model->GetActiveTab());
}

IN_PROC_BROWSER_TEST_F(
    SplitLayoutMenuPaneBrowserTest,
    FailedDesiredOrderReorderRestoresEntireExistingSplitTransaction) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(3, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_members =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(3u, original_members.size());
  const std::vector<tabs::TabInterface*> original_tab_order =
      CurrentTabOrder(tab_strip_model);
  const auto original_split_ids = tab_strip_model->ListSplits();
  const split_tabs::SplitTabVisualData original_visual_data =
      *tab_strip_model->GetSplitData(split_id)->visual_data();
  tabs::TabInterface* const original_active = tab_strip_model->GetActiveTab();

  ui::OSExchangeData data;
  drag::WriteRuntimeSidebarTabDragPayload(
      &data, original_members[0]->GetHandle().raw_value(), u"Pane");
  SplitDropController controller(tab_strip_model,
                                 /*browser_sidebar_host=*/nullptr,
                                 /*overlay_view=*/nullptr);
  // [A, B, C] -> [B, C, A] takes two model reorders. Fail after the
  // first one to prove both the partial order and changed arrangement roll
  // back.
  controller.FailApplyDesiredOrderAfterForTesting(1u);

  const std::vector<SplitDropPane> panes = {
      {.pane_index = 0,
       .bounds = gfx::Rect(0, 0, 130, 300),
       .web_contents = original_members[0]->GetContents()},
      {.pane_index = 1,
       .bounds = gfx::Rect(130, 0, 140, 300),
       .web_contents = original_members[1]->GetContents()},
      {.pane_index = 2,
       .bounds = gfx::Rect(270, 0, 130, 300),
       .web_contents = original_members[2]->GetContents()},
  };
  ASSERT_TRUE(
      controller.UpdateDrag(data, gfx::Point(335, 298), panes).has_value());
  EXPECT_FALSE(controller.PerformDrop(data, gfx::Point(335, 298), panes));

  EXPECT_EQ(original_tab_order, CurrentTabOrder(tab_strip_model));
  EXPECT_EQ(original_split_ids, tab_strip_model->ListSplits());
  ASSERT_TRUE(tab_strip_model->ContainsSplit(split_id));
  EXPECT_EQ(original_members,
            tab_strip_model->GetSplitData(split_id)->ListTabs());
  EXPECT_EQ(original_visual_data,
            *tab_strip_model->GetSplitData(split_id)->visual_data());
  EXPECT_EQ(
      original_visual_data.split_layout(),
      tab_strip_model->GetSplitData(split_id)->visual_data()->split_layout());
  EXPECT_EQ(
      original_visual_data.arrangement(),
      tab_strip_model->GetSplitData(split_id)->visual_data()->arrangement());
  for (tabs::TabInterface* member : original_members) {
    ASSERT_TRUE(member->GetSplit().has_value());
    EXPECT_EQ(split_id, *member->GetSplit());
  }
  EXPECT_EQ(original_active, tab_strip_model->GetActiveTab());
}

IN_PROC_BROWSER_TEST_F(
    SplitLayoutMenuPaneBrowserTest,
    FailedDesiredOrderAddRestoresEntireOriginalSplitTransaction) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(4, tab_strip_model->count());
  tabs::TabInterface* const source = tab_strip_model->GetTabAtIndex(0);
  tabs::TabInterface* const background = tab_strip_model->GetTabAtIndex(3);
  tab_strip_model->ActivateTabAt(1);
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {2},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_members =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, original_members.size());
  ASSERT_FALSE(source->GetSplit().has_value());
  ASSERT_FALSE(background->GetSplit().has_value());
  const std::vector<tabs::TabInterface*> original_tab_order =
      CurrentTabOrder(tab_strip_model);
  const auto original_split_ids = tab_strip_model->ListSplits();
  const split_tabs::SplitTabVisualData original_visual_data =
      *tab_strip_model->GetSplitData(split_id)->visual_data();
  tabs::TabInterface* const original_active = tab_strip_model->GetActiveTab();

  ui::OSExchangeData data;
  drag::WriteRuntimeSidebarTabDragPayload(
      &data, source->GetHandle().raw_value(), u"Pane");
  SplitDropController controller(tab_strip_model,
                                 /*browser_sidebar_host=*/nullptr,
                                 /*overlay_view=*/nullptr);
  // CreateOrAdd first replaces the two-pane split with [source, A, B]. The
  // requested [A, B, source] order needs two moves; fail after the first.
  controller.FailApplyDesiredOrderAfterForTesting(1u);

  const std::vector<SplitDropPane> panes = {
      {.pane_index = 0,
       .bounds = gfx::Rect(0, 0, 200, 300),
       .web_contents = original_members[0]->GetContents()},
      {.pane_index = 1,
       .bounds = gfx::Rect(200, 0, 200, 300),
       .web_contents = original_members[1]->GetContents()},
  };
  ASSERT_TRUE(
      controller.UpdateDrag(data, gfx::Point(300, 298), panes).has_value());
  EXPECT_FALSE(controller.PerformDrop(data, gfx::Point(300, 298), panes));

  EXPECT_EQ(original_tab_order, CurrentTabOrder(tab_strip_model));
  EXPECT_EQ(original_split_ids, tab_strip_model->ListSplits());
  ASSERT_TRUE(tab_strip_model->ContainsSplit(split_id));
  EXPECT_EQ(original_members,
            tab_strip_model->GetSplitData(split_id)->ListTabs());
  EXPECT_EQ(original_visual_data,
            *tab_strip_model->GetSplitData(split_id)->visual_data());
  EXPECT_EQ(
      original_visual_data.split_layout(),
      tab_strip_model->GetSplitData(split_id)->visual_data()->split_layout());
  EXPECT_EQ(
      original_visual_data.arrangement(),
      tab_strip_model->GetSplitData(split_id)->visual_data()->arrangement());
  for (tabs::TabInterface* member : original_members) {
    ASSERT_TRUE(member->GetSplit().has_value());
    EXPECT_EQ(split_id, *member->GetSplit());
  }
  EXPECT_FALSE(source->GetSplit().has_value());
  EXPECT_FALSE(background->GetSplit().has_value());
  EXPECT_EQ(original_active, tab_strip_model->GetActiveTab());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       PaneMiniToolbarPublishesRuntimeDragIdentity) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, panes.size());

  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  MultiContentsView* const multi_contents_view =
      browser_view->multi_contents_view();
  ASSERT_TRUE(multi_contents_view);
  ASSERT_TRUE(multi_contents_view->IsInSplitView());
  MultiContentsViewMiniToolbar* const drag_handle =
      multi_contents_view->mini_toolbar_for_testing(0);
  ASSERT_TRUE(drag_handle);

  const gfx::Point press_point(8, 8);
  views::DragController* const drag_controller =
      drag_handle->drag_controller();
  ASSERT_TRUE(drag_controller);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            drag_controller->GetDragOperationsForView(drag_handle,
                                                       press_point));
  // Widget::RunDragDropLoop() invokes this hook before requesting drag data.
  // Mirror that runtime order so the source pane is active before its payload
  // identity is captured.
  drag_controller->OnWillStartDragForView(drag_handle);
  EXPECT_EQ(panes[0], tab_strip_model->GetActiveTab());
  ui::OSExchangeData data;
  drag_controller->WriteDragDataForView(drag_handle, press_point, &data);

  const std::optional<drag::SidebarTabDragPayload> payload =
      drag::ReadSidebarTabDragPayload(data);
  ASSERT_TRUE(payload.has_value());
  ASSERT_TRUE(payload->runtime_tab_handle.has_value());
  EXPECT_EQ(panes[0]->GetHandle().raw_value(), *payload->runtime_tab_handle);
  EXPECT_EQ(panes[0], tab_strip_model->GetActiveTab());
}

// The sidebar's split-row segments are Ahoi's per-pane tab strips. A tab
// dropped on a segment edge must reorder the living panes and select the
// pointed layout through the same TabStripModel state the content drag uses.
IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       TabStripDropReordersPaneAndSelectsPointedLayout) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, panes.size());

  ASSERT_TRUE(sidebar::PlacePaneAtDropZone(
      tab_strip_model, panes[0], panes[1], split_drop::DropZone::kBottom));

  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(split_id);
  ASSERT_TRUE(split_data);
  EXPECT_EQ((std::vector<tabs::TabInterface*>{panes[1], panes[0]}),
            split_data->ListTabs());
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            split_data->visual_data()->split_layout());
  // Exactly one pane is active and it is the dropped tab, like a content drop.
  EXPECT_EQ(panes[0], tab_strip_model->GetActiveTab());
  EXPECT_EQ(2, tab_strip_model->count());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       TabStripDropAddsUnsplitTabWithPointedLayout) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(3, tab_strip_model->count());
  // `AddToNewSplit` adds the active tab implicitly for a single index, so
  // activate the pane partner before creating the pair.
  tab_strip_model->ActivateTabAt(1);
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, panes.size());
  tabs::TabInterface* source = nullptr;
  for (tabs::TabInterface* tab : *tab_strip_model) {
    if (!tab->GetSplit().has_value()) {
      source = tab;
    }
  }
  ASSERT_TRUE(source);

  ASSERT_TRUE(sidebar::PlacePaneAtDropZone(tab_strip_model, source, panes[0],
                                           split_drop::DropZone::kTop));

  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(split_id);
  ASSERT_TRUE(split_data);
  // Cross-axis insertion keeps the untouched pane as the leading main pane,
  // exactly as the content-drop intent mapper decides it.
  EXPECT_EQ(
      (std::vector<tabs::TabInterface*>{panes[1], source, panes[0]}),
      split_data->ListTabs());
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide,
            split_data->visual_data()->split_layout());
  EXPECT_EQ(split_tabs::SplitTabArrangement::kMainEnd,
            split_data->visual_data()->arrangement());
  EXPECT_EQ(source, tab_strip_model->GetActiveTab());
  EXPECT_EQ(3, tab_strip_model->count());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       TabStripDropKeepsThreePaneMainArrangementRule) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(3, tab_strip_model->count());
  tab_strip_model->ActivateTabAt(0);
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0, 1, 2},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(3u, panes.size());

  ASSERT_TRUE(sidebar::PlacePaneAtDropZone(
      tab_strip_model, panes[0], panes[2], split_drop::DropZone::kTop));

  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(split_id);
  ASSERT_TRUE(split_data);
  EXPECT_EQ(
      (std::vector<tabs::TabInterface*>{panes[1], panes[0], panes[2]}),
      split_data->ListTabs());
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide,
            split_data->visual_data()->split_layout());
  EXPECT_EQ(split_tabs::SplitTabArrangement::kMainStart,
            split_data->visual_data()->arrangement());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuPaneBrowserTest,
                       TabStripDropKeepsOtherGroupAndFullGroupIntact) {
  for (int index = 0; index < 4; ++index) {
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  }
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(5, tab_strip_model->count());
  tab_strip_model->ActivateTabAt(0);
  const split_tabs::SplitTabId first_split = tab_strip_model->AddToNewSplit(
      {0, 1}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  tab_strip_model->ActivateTabAt(2);
  const split_tabs::SplitTabId second_split = tab_strip_model->AddToNewSplit(
      {2, 3, 4}, split_tabs::SplitTabVisualData::ForThreePane(
                     split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> first_panes =
      tab_strip_model->GetSplitData(first_split)->ListTabs();
  const std::vector<tabs::TabInterface*> second_panes =
      tab_strip_model->GetSplitData(second_split)->ListTabs();
  ASSERT_EQ(2u, first_panes.size());
  ASSERT_EQ(3u, second_panes.size());

  std::vector<tabs::TabInterface*> original_order;
  for (tabs::TabInterface* tab : *tab_strip_model) {
    original_order.push_back(tab);
  }
  const auto original_splits = tab_strip_model->ListSplits();
  const split_tabs::SplitTabVisualData first_visual =
      *tab_strip_model->GetSplitData(first_split)->visual_data();
  const split_tabs::SplitTabVisualData second_visual =
      *tab_strip_model->GetSplitData(second_split)->visual_data();

  // A pane from another group and a full group both stay untouched: the drop
  // must never dissolve a foreign split or hide an existing pane.
  EXPECT_FALSE(sidebar::PlacePaneAtDropZone(
      tab_strip_model, first_panes[0], second_panes[1],
      split_drop::DropZone::kLeft));
  EXPECT_EQ(original_order, CurrentTabOrder(tab_strip_model));
  EXPECT_EQ(original_splits, tab_strip_model->ListSplits());
  EXPECT_EQ(first_panes,
            tab_strip_model->GetSplitData(first_split)->ListTabs());
  EXPECT_EQ(second_panes,
            tab_strip_model->GetSplitData(second_split)->ListTabs());
  EXPECT_EQ(first_visual,
            *tab_strip_model->GetSplitData(first_split)->visual_data());
  EXPECT_EQ(second_visual,
            *tab_strip_model->GetSplitData(second_split)->visual_data());
}

}  // namespace
}  // namespace ahoi::split_drop
