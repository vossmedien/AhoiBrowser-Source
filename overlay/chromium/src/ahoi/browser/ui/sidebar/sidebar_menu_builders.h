// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_MENU_BUILDERS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_MENU_BUILDERS_H_

#include <memory>
#include <string>
#include <string_view>

#include "ahoi/browser/menus/menu_icons.h"
#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/menus/simple_menu_model.h"

namespace ahoi::sidebar {

// Fallback for menus without a colour provider; views pass kErrorText.
inline constexpr SkColor kDestructiveMenuColor =
    SkColorSetRGB(0xD6, 0x45, 0x45);

// The menu text in the configured UI language: the sidebar's structure
// strings that have no resource of their own.
std::u16string SidebarMenuText(std::u16string_view german,
                               std::u16string_view english);

// What one tab row offers (#110): open and saved tabs share one menu, built
// by BuildTabMenu, so the same action sits at the same place with the same
// words and icon in both. The first level keeps at most
// menus::kMaxFirstLevelMenuRows rows; the rarer actions sit in "Mehr ›", the
// destructive ones end the menu with a red label.
struct TabMenuSpec {
  // A saved page row; otherwise a temporary tab open in this window.
  bool saved = false;
  // A saved row that is only temporary: it archives instead of offering a
  // favorite or a home address; rename and trash stay.
  bool temporary = false;
  bool favorite = false;
  // Favorites can change in this Profile.
  bool favorites_available = false;
  // An open tab to sleep, close or split.
  bool open = false;
  bool sleeping = false;
  bool split = false;
  // Archiving takes the whole split.
  bool archive_split = false;
  bool page_actions = false;
  bool reading_mode_available = false;
  // Optional submenus prepared by the caller.
  raw_ptr<ui::SimpleMenuModel> split_arrange = nullptr;
  raw_ptr<ui::SimpleMenuModel> move_to = nullptr;
  raw_ptr<ui::SimpleMenuModel> site_group = nullptr;
  // The trash row's icon: destructive actions show red and sit at the end
  // (board 20 Nov).
  SkColor destructive_color = kDestructiveMenuColor;
};

// The submenus BuildTabMenu creates; they must outlive the shown menu.
struct TabMenuSubmenus {
  std::unique_ptr<ui::SimpleMenuModel> split;
  std::unique_ptr<ui::SimpleMenuModel> home;
  std::unique_ptr<ui::SimpleMenuModel> more;
};

void BuildTabMenu(const TabMenuSpec& spec,
                  menus::ActionMenuModel& model,
                  TabMenuSubmenus& submenus,
                  ui::SimpleMenuModel::Delegate* delegate,
                  SkColor icon_color);

// The five sidebar switches, hiding or pinning the sidebar and the way to
// the settings page: the Space menu's "Ansicht ›" and the sidebar's ⋮ menu.
void AppendSidebarViewItems(ui::SimpleMenuModel& model,
                            bool sidebar_hidden,
                            SkColor icon_color);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_MENU_BUILDERS_H_
