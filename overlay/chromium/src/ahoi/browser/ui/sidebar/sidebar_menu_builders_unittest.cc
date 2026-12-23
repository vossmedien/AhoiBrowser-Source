// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_menu_builders.h"

#include <vector>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/color/color_id.h"
#include "ui/menus/simple_menu_model.h"

namespace ahoi::sidebar {
namespace {

std::vector<int> CommandIds(const ui::SimpleMenuModel& model) {
  std::vector<int> ids;
  for (size_t index = 0; index < model.GetItemCount(); ++index) {
    ids.push_back(model.GetTypeAt(index) == ui::MenuModel::TYPE_SEPARATOR
                      ? -1
                      : model.GetCommandIdAt(index));
  }
  return ids;
}

// #110: open and saved tabs share one builder; the shared actions keep their
// place, every row has an icon and the destructive ones end the menu.
TEST(SidebarMenuBuildersTest, OpenAndSavedTabsShareOneMenu) {
  ui::SimpleMenuModel move_to(nullptr);
  move_to.AddItem(kMoveToDestinationCommandBase, u"Inbox");

  TabMenuSpec open;
  open.open = true;
  open.page_actions = true;
  open.split = true;
  open.move_to = &move_to;
  ui::SimpleMenuModel site_group(nullptr);
  open.site_group = &site_group;
  menus::ActionMenuModel open_menu(nullptr);
  TabMenuSubmenus open_submenus;
  BuildTabMenu(open, open_menu, open_submenus, nullptr, SK_ColorBLACK);

  TabMenuSpec saved = open;
  saved.saved = true;
  saved.favorites_available = true;
  menus::ActionMenuModel saved_menu(nullptr);
  TabMenuSubmenus saved_submenus;
  BuildTabMenu(saved, saved_menu, saved_submenus, nullptr, SK_ColorBLACK);

  EXPECT_TRUE(menus::HasUniformIconGroups(open_menu));
  EXPECT_TRUE(menus::HasUniformIconGroups(saved_menu));
  for (size_t index = 0; index < open_menu.GetItemCount(); ++index) {
    if (open_menu.GetTypeAt(index) != ui::MenuModel::TYPE_SEPARATOR) {
      EXPECT_FALSE(open_menu.GetIconAt(index).IsEmpty()) << index;
    }
  }
  EXPECT_EQ((std::vector<int>{kActivateNode, kSaveTemporaryTab, kCopyActivePageLink,
                              -1, kMoveTo, kSplitMenu,
                              kTabMoreMenu, -1, kArchiveTemporaryTab,
                              kCloseRuntimeTab}),
            CommandIds(open_menu));
  EXPECT_EQ((std::vector<int>{kActivateNode, kToggleFavorite, kCopyActivePageLink,
                              -1, kMoveTo, kSplitMenu,
                              kTabMoreMenu, -1, kCloseRuntimeTab, kDeleteNode}),
            CommandIds(saved_menu));
  // The rarer actions in "Mehr ›".
  ASSERT_TRUE(saved_submenus.more);
  EXPECT_EQ((std::vector<int>{kHomeAddressMenu, -1, kCopyActivePageMarkdownLink,
                              kOpenActivePageInReadingMode, -1, kSleepTab,
                              kToggleNeverSleep, -1, kCreateGroupAroundNode,
                              kSiteGroupMenu, kDuplicateNode, kRenameNode,
                              kKeepOpenOnly}),
            CommandIds(*saved_submenus.more));
  EXPECT_TRUE(menus::HasUniformIconGroups(*saved_submenus.more));
  // Only the trash is destructive: red label and icon, at the very end.
  const size_t trash = saved_menu.GetItemCount() - 1;
  EXPECT_EQ(kDeleteNode, saved_menu.GetCommandIdAt(trash));
  EXPECT_EQ(ui::ColorId(ui::kColorSysError),
            saved_menu.GetForegroundColorId(trash));
  EXPECT_FALSE(saved_menu.GetForegroundColorId(trash - 1).has_value());
  EXPECT_FALSE(open_menu.GetForegroundColorId(0).has_value());
  ASSERT_TRUE(open_submenus.split);
  EXPECT_TRUE(menus::HasUniformIconGroups(*open_submenus.split));
  ASSERT_TRUE(saved_submenus.home);
  EXPECT_FALSE(open_submenus.home);
}

// #110 K3 (board 20 Nov): at most eight rows on the first level of every
// tab menu, "Mehr ›" included, for each kind of row and state.
TEST(SidebarMenuBuildersTest, TabMenusKeepAtMostEightFirstLevelRows) {
  ui::SimpleMenuModel move_to(nullptr);
  move_to.AddItem(kMoveToDestinationCommandBase, u"Inbox");
  ui::SimpleMenuModel arrange(nullptr);
  arrange.AddItem(kArrangeSplit, u"Arrange");
  for (const bool saved : {false, true}) {
    for (const bool temporary : {false, true}) {
      for (const bool open : {false, true}) {
        for (const bool favorite : {false, true}) {
          TabMenuSpec spec;
          spec.saved = saved;
          spec.temporary = temporary;
          spec.open = open || !saved;
          spec.favorites_available = true;
          spec.favorite = favorite;
          spec.split = spec.open;
          spec.archive_split = spec.split;
          spec.page_actions = true;
          spec.split_arrange = &arrange;
          spec.move_to = &move_to;
          menus::ActionMenuModel menu(nullptr);
          TabMenuSubmenus submenus;
          BuildTabMenu(spec, menu, submenus, nullptr, SK_ColorBLACK);
          EXPECT_LE(menus::CountFirstLevelRows(menu),
                    menus::kMaxFirstLevelMenuRows)
              << saved << temporary << open << favorite;
          EXPECT_TRUE(menus::HasUniformIconGroups(menu));
        }
      }
    }
  }
}

TEST(SidebarMenuBuildersTest, ViewItemsCarryTheFiveSidebarSwitches) {
  ui::SimpleMenuModel model(nullptr);
  AppendSidebarViewItems(model, /*sidebar_hidden=*/false, SK_ColorBLACK);
  EXPECT_EQ((std::vector<int>{kToggleFloatingSidebar, kToggleSidebarPosition, -1,
                              kToggleBookmarkShelf, kToggleFavoritesSection,
                              kToggleUnreadBadges, -1, kToggleSidebarVisibility,
                              -1, kOpenAhoiSettings}),
            CommandIds(model));
  EXPECT_TRUE(menus::HasUniformIconGroups(model));
}

}  // namespace
}  // namespace ahoi::sidebar
