// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_menu_builders.h"

#include <string>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_types.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/string_util.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"

namespace ahoi::sidebar {
namespace {

std::u16string Text(int message_id) {
  return l10n_util::GetStringUTF16(message_id);
}

void AddItem(ui::SimpleMenuModel& model,
             int command_id,
             const std::u16string& label,
             const gfx::VectorIcon& icon,
             SkColor color) {
  model.AddItemWithIcon(command_id, label, menus::MenuIcon(icon, color));
}

void AddCheck(ui::SimpleMenuModel& model,
              int command_id,
              const std::u16string& label,
              const gfx::VectorIcon& icon,
              SkColor color) {
  model.AddCheckItem(command_id, label);
  model.SetIcon(model.GetItemCount() - 1, menus::MenuIcon(icon, color));
}

void AppendSplitSubmenu(const TabMenuSpec& spec,
                        ui::SimpleMenuModel& model,
                        TabMenuSubmenus& submenus,
                        ui::SimpleMenuModel::Delegate* delegate,
                        SkColor color) {
  submenus.split = std::make_unique<ui::SimpleMenuModel>(delegate);
  ui::SimpleMenuModel& split = *submenus.split;
  AddCheck(split, kSplitSideBySide, Text(IDS_SPLIT_TAB_SHOW_SIDE_BY_SIDE),
           kSplitSceneLeftIcon, color);
  AddCheck(split, kSplitStacked, Text(IDS_SPLIT_TAB_SHOW_STACKED),
           kSplitSceneDownIcon, color);
  AddItem(split, kReverseSplit, Text(IDS_SPLIT_TAB_REVERSE_VIEWS),
          kSplitSceneRightIcon, color);
  if (spec.split_arrange) {
    split.AddSeparator(ui::NORMAL_SEPARATOR);
    split.AddSubMenuWithIcon(kArrangeSplit, Text(IDS_TAB_CXMENU_ARRANGE_SPLIT),
                             spec.split_arrange.get(),
                             menus::MenuIcon(kSplitSceneIcon, color));
  }
  split.AddSeparator(ui::NORMAL_SEPARATOR);
  AddItem(split, kSeparateSplit, Text(IDS_SPLIT_TAB_SEPARATE_VIEWS),
          kUngroupIcon, color);
  model.AddSubMenuWithIcon(
      kSplitMenu, SidebarMenuText(u"Split-Ansicht", u"Split view"),
      submenus.split.get(), menus::MenuIcon(kSplitSceneIcon, color));
}

}  // namespace

std::u16string SidebarMenuText(std::u16string_view german,
                               std::u16string_view english) {
  return std::u16string(
      base::StartsWith(base::i18n::GetDefaultIcuLocale().tag_string(), "de",
                       base::CompareCase::INSENSITIVE_ASCII)
          ? german
          : english);
}

void BuildTabMenu(const TabMenuSpec& spec,
                  menus::ActionMenuModel& model,
                  TabMenuSubmenus& submenus,
                  ui::SimpleMenuModel::Delegate* delegate,
                  SkColor color) {
  const bool keeps = spec.saved && !spec.temporary;
  submenus.more = std::make_unique<ui::SimpleMenuModel>(delegate);
  ui::SimpleMenuModel& more = *submenus.more;

  // Open it and keep it.
  AddItem(model, kActivateNode, Text(IDS_AHOI_CONTEXT_OPEN), kTabIcon, color);
  if (keeps && spec.favorites_available) {
    AddItem(model, kToggleFavorite,
            spec.favorite
                ? SidebarMenuText(u"Aus Favoriten entfernen",
                                  u"Remove from favorites")
                : SidebarMenuText(u"Zu Favoriten", u"Add to favorites"),
            kStarIcon, color);
  } else if (!spec.saved) {
    AddItem(model, kSaveTemporaryTab,
            SidebarMenuText(u"Lesezeichen hinzufügen", u"Add bookmark"),
            kStarIcon, color);
  }

  if (spec.page_actions) {
    AddItem(model, kCopyActivePageLink, Text(IDS_AHOI_COPY_ACTIVE_PAGE_LINK),
            vector_icons::kLinkIcon, color);
  }

  // Put the destinations together, between direct actions and closing.
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  if (spec.move_to) {
    model.AddSubMenuWithIcon(kMoveTo, Text(IDS_AHOI_CONTEXT_MOVE_TO),
                             spec.move_to.get(),
                             menus::MenuIcon(kMoveGroupIcon, color));
  }

  if (spec.open && spec.split) {
    AppendSplitSubmenu(spec, model, submenus, delegate, color);
  }

  // "Mehr ›": the rarer actions, grouped as on the first level before.
  if (keeps && spec.favorites_available && spec.favorite) {
    AddItem(more, kMoveFavoriteEarlier,
            SidebarMenuText(u"Favorit nach vorne", u"Move favorite earlier"),
            kStarIcon, color);
    AddItem(more, kMoveFavoriteLater,
            SidebarMenuText(u"Favorit nach hinten", u"Move favorite later"),
            kStarIcon, color);
  }
  if (keeps) {
    submenus.home = std::make_unique<ui::SimpleMenuModel>(delegate);
    AddItem(*submenus.home, kGoToSavedHome,
            SidebarMenuText(u"Zur Ausgangsadresse", u"Go to home address"),
            kHomeIcon, color);
    AddItem(*submenus.home, kSetSavedHome,
            SidebarMenuText(u"Aktuelle Seite als Ausgangsadresse",
                            u"Use current page as home address"),
            kHomeIcon, color);
    more.AddSubMenuWithIcon(
        kHomeAddressMenu, SidebarMenuText(u"Ausgangsadresse", u"Home address"),
        submenus.home.get(), menus::MenuIcon(kHomeIcon, color));
  }
  if (spec.page_actions) {
    if (more.GetItemCount() > 0) {
      more.AddSeparator(ui::NORMAL_SEPARATOR);
    }
    AddItem(more, kCopyActivePageMarkdownLink,
            Text(IDS_AHOI_COPY_ACTIVE_PAGE_LINK_AS_MARKDOWN),
            vector_icons::kContentCopyIcon, color);
    AddItem(more, kOpenActivePageInReadingMode,
            Text(spec.reading_mode_available
                     ? IDS_AHOI_OPEN_ACTIVE_PAGE_IN_READING_MODE
                     : IDS_AHOI_READING_MODE_UNAVAILABLE),
            kMenuBookIcon, color);
  }
  if (spec.open) {
    if (more.GetItemCount() > 0) {
      more.AddSeparator(ui::NORMAL_SEPARATOR);
    }
    AddItem(more, spec.sleeping ? kWakeTab : kSleepTab,
            Text(spec.sleeping ? IDS_AHOI_CONTEXT_WAKE_TAB
                               : IDS_AHOI_CONTEXT_SLEEP_TAB),
            vector_icons::kPauseIcon, color);
    // The check mark shows the state; the label stays the same.
    AddCheck(more, kToggleNeverSleep, Text(IDS_AHOI_CONTEXT_NEVER_SLEEP_SITE),
             kKeepIcon, color);
  }
  if (more.GetItemCount() > 0) {
    more.AddSeparator(ui::NORMAL_SEPARATOR);
  }
  AddItem(more, kCreateGroupAroundNode,
          Text(IDS_AHOI_CONTEXT_NEW_GROUP_WITH_TAB), kGroupCustomIcon, color);
  if (spec.site_group) {
    more.AddSubMenuWithIcon(
        kSiteGroupMenu, SidebarMenuText(u"Website-Gruppe", u"Site group"),
        spec.site_group.get(),
        menus::MenuIcon(vector_icons::kGlobeIcon, color));
  }
  AddItem(more, kDuplicateNode, Text(IDS_AHOI_CONTEXT_DUPLICATE),
          vector_icons::kContentCopyIcon, color);
  if (spec.saved) {
    AddItem(more, kRenameNode, Text(IDS_AHOI_CONTEXT_RENAME),
            vector_icons::kEditIcon, color);
  }
  if (spec.saved) {
    AddItem(more, kKeepOpenOnly, Text(IDS_TAB_CXMENU_UNPIN_TAB), kKeepOffIcon,
            color);
  }
  model.AddSubMenuWithIcon(kTabMoreMenu, SidebarMenuText(u"Mehr", u"More"),
                           submenus.more.get(),
                           menus::MenuIcon(kMoreVertIcon, color));

  // Letting it go: the end of the menu, the destructive row in red.
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  if (!keeps) {
    AddItem(model, kArchiveTemporaryTab,
            spec.archive_split
                ? SidebarMenuText(u"Split archivieren", u"Archive split")
                : SidebarMenuText(u"Tab archivieren", u"Archive tab"),
            vector_icons::kHistoryIcon, color);
  }
  if (spec.open) {
    AddItem(model, kCloseRuntimeTab, Text(IDS_TAB_CXMENU_CLOSETAB), kCloseIcon,
            color);
  }
  if (spec.saved) {
    AddItem(model, kDeleteNode, Text(IDS_AHOI_CONTEXT_MOVE_TO_TRASH),
            kDeleteIcon, spec.destructive_color);
    model.SetDestructive(kDeleteNode);
  }
}

void AppendSidebarViewItems(ui::SimpleMenuModel& model,
                            bool sidebar_hidden,
                            SkColor color) {
  AddCheck(model, kToggleFloatingSidebar,
           Text(IDS_AHOI_CONTEXT_FLOATING_SIDEBAR), kDockToLeftIcon, color);
  AddCheck(model, kToggleSidebarPosition,
           SidebarMenuText(u"Seitenleiste rechts", u"Sidebar on the right"),
           kDockToRightIcon, color);
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  AddCheck(model, kToggleBookmarkShelf,
           SidebarMenuText(u"Lesezeichen", u"Bookmarks"), kBookmarkManagerIcon,
           color);
  AddCheck(model, kToggleFavoritesSection,
           SidebarMenuText(u"Schnelleinstiege", u"Quick access"),
           kRocketLaunchIcon, color);
  AddCheck(model, kToggleUnreadBadges,
           SidebarMenuText(u"Ungelesene Einträge", u"Unread counts"),
           vector_icons::kNotificationsIcon, color);
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  // A hidden sidebar opens this menu only while it is revealed at the window
  // edge, where the command pins it again (#106 K1).
  AddItem(model, kToggleSidebarVisibility,
          sidebar_hidden
              ? SidebarMenuText(u"Seitenleiste anheften", u"Pin sidebar")
              : Text(IDS_AHOI_CONTEXT_HIDE_SIDEBAR),
          kLeftPanelCloseFlippableIcon, color);
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  AddItem(model, kOpenAhoiSettings,
          SidebarMenuText(u"Weitere Einstellungen …", u"More settings …"),
          kSettingsIcon, color);
}

}  // namespace ahoi::sidebar
