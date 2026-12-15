// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/split_layout_menu_browser_test_base.h"

#include <algorithm>

namespace ahoi::split_drop {
namespace {

// Since M154, AddToNewSplit() adds the active tab implicitly only for a
// single index. Multi-pane splits below therefore pass the active tab first,
// as the pivot, followed by the background tabs that complete the split.
IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       FocusedPaneCloseRetainsLiveHostsUntilOnePane) {
  for (int index = 0; index < 3; ++index) {
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  }
  TabStripModel* const model = browser()->GetTabStripModel();
  const auto split = model->AddToNewSplit(
      {model->active_index(), 0, 1, 2},
      split_tabs::SplitTabVisualData::ForFourPane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  BrowserView* const view = BrowserView::GetBrowserViewForBrowser(browser());
  MultiContentsView* const hosts = view->multi_contents_view();
  std::vector<std::pair<tabs::TabInterface*, ContentsContainerView*>> live;
  for (auto* tab : model->GetSplitData(split)->ListTabs()) {
    ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
    auto* const host = hosts->GetContentsContainerViewFor(tab->GetContents());
    ASSERT_TRUE(host);
    live.emplace_back(tab, host);
  }
  // Close a middle, last and first member, with native page focus each time.
  for (size_t position : {1u, 2u, 0u}) {
    auto* const closing = live[position].first;
    model->ActivateTabAt(model->GetIndexOfTab(closing));
    live[position].second->contents_view()->RequestFocus();
    live.erase(live.begin() + position);
    closing->Close();
    base::RunLoop().RunUntilIdle();
    ASSERT_EQ(live.size(), static_cast<size_t>(model->count()));
    ASSERT_EQ(live.size(), hosts->GetVisiblePaneCount());
    // Continue at the same slot, or the previous slot at the end.
    EXPECT_EQ(live[std::min(position, live.size() - 1)].first,
              model->GetActiveTab());
    std::set<content::WebContents*> expected;
    for (const auto& [tab, original_host] : live) {
      expected.insert(tab->GetContents());
      if (live.size() > 1u) {
        EXPECT_EQ(original_host,
                  hosts->GetContentsContainerViewFor(tab->GetContents()));
      }
    }
    std::set<content::WebContents*> presented;
    for (ContentsContainerView* host : hosts->contents_container_views()) {
      if (host->GetVisible()) {
        ASSERT_TRUE(host->contents_view()->web_contents());
        EXPECT_TRUE(presented.insert(
            host->contents_view()->web_contents()).second);
      } else {
        EXPECT_EQ(nullptr, host->contents_view()->web_contents());
      }
    }
    EXPECT_EQ(expected, presented);
  }
  EXPECT_TRUE(model->ListSplits().empty());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       KeyboardReorderMovesOnlyFocusedPane) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const model = browser()->GetTabStripModel();
  const auto split = model->AddToNewSplit(
      {model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const auto original = model->GetSplitData(split)->ListTabs();
  ASSERT_EQ(3u, original.size());
  BrowserView* const view = BrowserView::GetBrowserViewForBrowser(browser());
  MultiContentsView* const hosts = view->multi_contents_view();
  auto* const focused_host =
      hosts->GetContentsContainerViewFor(original[0]->GetContents());
  ASSERT_TRUE(focused_host);
  model->ActivateTabAt(model->GetIndexOfTab(original[0]));
  focused_host->contents_view()->RequestFocus();
  EXPECT_TRUE(view->AcceleratorPressed(ui::Accelerator(
      ui::VKEY_RIGHT,
      ui::EF_COMMAND_DOWN | ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN)));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ((std::vector<tabs::TabInterface*>{original[1], original[0],
                                           original[2]}),
            model->GetSplitData(split)->ListTabs());
  EXPECT_EQ(original[0], model->GetActiveTab());
  EXPECT_EQ(focused_host,
            hosts->GetContentsContainerViewFor(original[0]->GetContents()));
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       ThreePanePresetsKeepWebContents) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(tab_strip_model->count(), 3);
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_tabs =
      tab_strip_model->GetSplitData(split_id)->ListTabs();

  SplitTabMenuModel menu(tab_strip_model,
                         SplitTabMenuModel::MenuSource::kTabContextMenu, 2);
  const size_t columns_index =
      menu.GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kThreeColumns))
          .value();
  const size_t main_bottom_index =
      menu.GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kThreeMainBottom))
          .value();
  EXPECT_TRUE(menu.IsItemCheckedAt(columns_index));
  EXPECT_FALSE(menu.IsItemCheckedAt(main_bottom_index));

  menu.ActivatedAt(main_bottom_index);
  const split_tabs::SplitTabVisualData* const visual_data =
      tab_strip_model->GetSplitData(split_id)->visual_data();
  EXPECT_EQ(visual_data->split_layout(), split_tabs::SplitTabLayout::kStacked);
  EXPECT_EQ(visual_data->arrangement(),
            split_tabs::SplitTabArrangement::kMainEnd);
  EXPECT_DOUBLE_EQ(visual_data->split_ratio(), 0.5);
  EXPECT_DOUBLE_EQ(visual_data->secondary_split_ratio(), 0.5);
  EXPECT_TRUE(menu.IsItemCheckedAt(main_bottom_index));
  EXPECT_EQ(tab_strip_model->GetSplitData(split_id)->ListTabs(), original_tabs);

  menu.ActivatedAt(columns_index);
  EXPECT_EQ(visual_data->split_layout(),
            split_tabs::SplitTabLayout::kSideBySide);
  EXPECT_EQ(visual_data->arrangement(),
            split_tabs::SplitTabArrangement::kLinear);
  EXPECT_DOUBLE_EQ(visual_data->split_ratio(), 1.0 / 3.0);
  EXPECT_DOUBLE_EQ(visual_data->secondary_split_ratio(), 0.5);
  EXPECT_TRUE(menu.IsItemCheckedAt(columns_index));
  EXPECT_EQ(tab_strip_model->GetSplitData(split_id)->ListTabs(), original_tabs);
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       FourPanePresetsKeepWebContents) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(tab_strip_model->count(), 4);
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1, 2},
      split_tabs::SplitTabVisualData::ForFourPane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_tabs =
      tab_strip_model->GetSplitData(split_id)->ListTabs();

  SplitTabMenuModel menu(tab_strip_model,
                         SplitTabMenuModel::MenuSource::kTabContextMenu, 3);
  const size_t columns_index =
      menu.GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kFourGridColumnsFirst))
          .value();
  const size_t rows_index =
      menu.GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kFourGridRowsFirst))
          .value();
  EXPECT_TRUE(menu.IsItemCheckedAt(columns_index));
  EXPECT_FALSE(menu.IsItemCheckedAt(rows_index));

  menu.ActivatedAt(rows_index);
  const split_tabs::SplitTabVisualData* const visual_data =
      tab_strip_model->GetSplitData(split_id)->visual_data();
  EXPECT_EQ(visual_data->split_layout(), split_tabs::SplitTabLayout::kStacked);
  EXPECT_EQ(visual_data->arrangement(),
            split_tabs::SplitTabArrangement::kLinear);
  EXPECT_DOUBLE_EQ(visual_data->split_ratio(), 0.5);
  EXPECT_DOUBLE_EQ(visual_data->secondary_split_ratio(), 0.5);
  EXPECT_TRUE(menu.IsItemCheckedAt(rows_index));
  EXPECT_EQ(tab_strip_model->GetSplitData(split_id)->ListTabs(), original_tabs);
}

// SPLIT-10 / SPLIT-34: the sidebar row's "Arrange split view" submenu is
// the only pointer surface for the presets in Ahoi; it lists exactly the
// presets and applies them without replacing a WebContents.
IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       SidebarRowPresetSubmenuAppliesPresets) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  tab_strip_model->AddToNewSplit(
      {0}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  EXPECT_FALSE(sidebar::SidebarSplitPresetMenuModel::CreateFor(
      tab_strip_model, tab_strip_model->GetActiveTab()));
  ASSERT_TRUE(tab_strip_model->GetActiveTab()->GetSplit().has_value());
  tab_strip_model->RemoveSplit(*tab_strip_model->GetActiveTab()->GetSplit());

  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(3, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  std::unique_ptr<sidebar::SidebarSplitPresetMenuModel> menu =
      sidebar::SidebarSplitPresetMenuModel::CreateFor(tab_strip_model,
                                                      panes[0]);
  ASSERT_TRUE(menu);
  ASSERT_EQ(6u, menu->GetItemCount());
  for (size_t index = 0; index < menu->GetItemCount(); ++index) {
    EXPECT_EQ(ui::MenuModel::TYPE_CHECK, menu->GetTypeAt(index));
    EXPECT_TRUE(menu->IsEnabledAt(index));
  }
  const size_t columns =
      menu->GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kThreeColumns))
          .value();
  const size_t main_top =
      menu->GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kThreeMainTop))
          .value();
  EXPECT_TRUE(menu->IsItemCheckedAt(columns));
  menu->ActivatedAt(main_top);
  const split_tabs::SplitTabVisualData* const visual_data =
      tab_strip_model->GetSplitData(split_id)->visual_data();
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked, visual_data->split_layout());
  EXPECT_EQ(split_tabs::SplitTabArrangement::kMainStart,
            visual_data->arrangement());
  EXPECT_TRUE(menu->IsItemCheckedAt(main_top));
  EXPECT_FALSE(menu->IsItemCheckedAt(columns));
  EXPECT_EQ(panes, tab_strip_model->GetSplitData(split_id)->ListTabs());
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       SidebarRowPresetSubmenuOffersBothGridOrders) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1, 2},
      split_tabs::SplitTabVisualData::ForFourPane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  std::unique_ptr<sidebar::SidebarSplitPresetMenuModel> menu =
      sidebar::SidebarSplitPresetMenuModel::CreateFor(
          tab_strip_model, tab_strip_model->GetTabAtIndex(1));
  ASSERT_TRUE(menu);
  ASSERT_EQ(2u, menu->GetItemCount());
  const size_t rows =
      menu->GetIndexOfCommandId(
              CommandId(SplitTabMenuModel::CommandId::kFourGridRowsFirst))
          .value();
  EXPECT_FALSE(menu->IsItemCheckedAt(rows));
  menu->ActivatedAt(rows);
  EXPECT_EQ(
      split_tabs::SplitTabLayout::kStacked,
      tab_strip_model->GetSplitData(split_id)->visual_data()->split_layout());
  EXPECT_TRUE(menu->IsItemCheckedAt(rows));
}

// SPLIT-18 / SPLIT-37 (patch 0087): all panes of the active split are
// selected; Cmd+R must still reload only the focused pane.
IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       ReloadInThreePaneSplitReloadsOnlyActivePane) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(3u, panes.size());
  for (tabs::TabInterface* pane : panes) {
    ASSERT_TRUE(content::WaitForLoadStop(pane->GetContents()));
  }
  tabs::TabInterface* const active = tab_strip_model->GetActiveTab();
  ASSERT_EQ(3u, tab_strip_model->selection_model().size());

  chrome::Reload(browser(), WindowOpenDisposition::kCurrentTab);

  for (tabs::TabInterface* pane : panes) {
    EXPECT_EQ(pane == active,
              pane->GetContents()->GetController().GetPendingEntry() !=
                  nullptr);
  }
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       DragExtractionKeepsFourPaneRemainderAsThreePaneSplit) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(4, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1, 2},
      split_tabs::SplitTabVisualData::ForFourPane(
          split_tabs::SplitTabLayout::kStacked),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(4u, original_panes.size());
  std::vector<content::WebContents*> original_contents;
  for (tabs::TabInterface* pane : original_panes) {
    original_contents.push_back(pane->GetContents());
  }

  tabs::TabInterface* const extracted = original_panes[1];
  ASSERT_TRUE(sidebar::ExtractTabFromSplitPreservingRemainder(tab_strip_model,
                                                              extracted));

  EXPECT_EQ(4, tab_strip_model->count());
  EXPECT_FALSE(extracted->IsSplit());
  ASSERT_TRUE(tab_strip_model->ContainsSplit(split_id));
  const std::vector<tabs::TabInterface*> remaining =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  EXPECT_EQ((std::vector<tabs::TabInterface*>{
                original_panes[0], original_panes[2], original_panes[3]}),
            remaining);
  EXPECT_EQ(
      split_tabs::SplitTabLayout::kStacked,
      tab_strip_model->GetSplitData(split_id)->visual_data()->split_layout());
  for (size_t index = 0; index < original_panes.size(); ++index) {
    EXPECT_EQ(original_contents[index], original_panes[index]->GetContents());
  }
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       DragExtractionKeepsThreePaneRemainderAsTwoPaneSplit) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(3, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {tab_strip_model->active_index(), 0, 1},
      split_tabs::SplitTabVisualData::ForThreePane(
          split_tabs::SplitTabLayout::kStacked),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(3u, original_panes.size());
  std::vector<content::WebContents*> original_contents;
  for (tabs::TabInterface* pane : original_panes) {
    original_contents.push_back(pane->GetContents());
  }

  tabs::TabInterface* const extracted = original_panes[1];
  ASSERT_TRUE(sidebar::ExtractTabFromSplitPreservingRemainder(tab_strip_model,
                                                              extracted));

  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_FALSE(extracted->IsSplit());
  ASSERT_TRUE(tab_strip_model->ContainsSplit(split_id));
  EXPECT_EQ(
      (std::vector<tabs::TabInterface*>{original_panes[0], original_panes[2]}),
      tab_strip_model->GetSplitData(split_id)->ListTabs());
  for (tabs::TabInterface* pane :
       tab_strip_model->GetSplitData(split_id)->ListTabs()) {
    ASSERT_TRUE(pane->GetSplit().has_value());
    EXPECT_EQ(split_id, *pane->GetSplit());
  }
  EXPECT_EQ(
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kStacked),
      *tab_strip_model->GetSplitData(split_id)->visual_data());
  for (size_t index = 0; index < original_panes.size(); ++index) {
    EXPECT_EQ(original_contents[index], original_panes[index]->GetContents());
  }
}

IN_PROC_BROWSER_TEST_F(SplitLayoutMenuBrowserTest,
                       DragExtractionDissolvesTwoPaneSplit) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  ASSERT_EQ(2, tab_strip_model->count());
  const split_tabs::SplitTabId split_id = tab_strip_model->AddToNewSplit(
      {0}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  const std::vector<tabs::TabInterface*> original_panes =
      tab_strip_model->GetSplitData(split_id)->ListTabs();
  ASSERT_EQ(2u, original_panes.size());
  content::WebContents* const first_contents = original_panes[0]->GetContents();
  content::WebContents* const second_contents =
      original_panes[1]->GetContents();
  tabs::TabInterface* const original_active = tab_strip_model->GetActiveTab();

  ASSERT_TRUE(sidebar::ExtractTabFromSplitPreservingRemainder(
      tab_strip_model, original_panes[0]));

  EXPECT_EQ(2, tab_strip_model->count());
  EXPECT_FALSE(tab_strip_model->ContainsSplit(split_id));
  EXPECT_FALSE(original_panes[0]->IsSplit());
  EXPECT_FALSE(original_panes[1]->IsSplit());
  EXPECT_EQ(original_panes[0], tab_strip_model->GetTabAtIndex(0));
  EXPECT_EQ(original_panes[1], tab_strip_model->GetTabAtIndex(1));
  EXPECT_EQ(original_active, tab_strip_model->GetActiveTab());
  EXPECT_EQ(first_contents, original_panes[0]->GetContents());
  EXPECT_EQ(second_contents, original_panes[1]->GetContents());
}

}  // namespace
}  // namespace ahoi::split_drop
