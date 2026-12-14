// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MENUS_MENU_ICONS_H_
#define AHOI_BROWSER_MENUS_MENU_ICONS_H_

#include <cstdint>
#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/containers/flat_set.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/menus/simple_menu_model.h"

namespace gfx {
struct VectorIcon;
}

namespace ui {
class MenuModel;
class SimpleMenuModel;
}  // namespace ui

namespace ahoi::menus {

// The one icon pipeline of every Ahoi menu (#110). The pinned Cocoa menus
// take image icons but not vector-icon models, so each icon is rasterised in
// the menu's icon colour at the menu's icon size. Views menus take the same
// images, so a row looks the same in either.
ui::ImageModel MenuIcon(const gfx::VectorIcon& icon, SkColor color);

// A Workspace in a menu list: a round mark in its colour with its emoji or,
// without one, the initial of its name (board 20 Nov, "Space-Farbe und
// Kürzel statt Ordner-Icon"). `fallback` colours a Workspace without accent.
ui::ImageModel WorkspaceMenuIcon(std::optional<uint32_t> accent_argb,
                                 std::u16string_view emoji,
                                 std::u16string_view name,
                                 SkColor fallback);

// Rows of static constexpr icon tables; `icon` points at a static vector
// icon, which raw_ptr cannot hold in a constant expression.
struct MenuIconSpec {
  int command_id;
  RAW_PTR_EXCLUSION const gfx::VectorIcon* icon;
};

// Gives each listed command present in `model` its icon.
void SetMenuIcons(ui::SimpleMenuModel& model,
                  SkColor color,
                  base::span<const MenuIconSpec> icons);

// The most first-level rows of a compact Ahoi menu, "Mehr ›" included
// (board 20 Nov, #110).
inline constexpr size_t kMaxFirstLevelMenuRows = 8;

// The visible first-level rows of `model`, separators and titles left out.
size_t CountFirstLevelRows(ui::MenuModel& model);

// A menu whose destructive rows carry a red label as well as a red icon
// (board 20 Nov: "destruktive Einträge rot und unten"). Views menus resolve
// the colour id; the Cocoa menu maps it to the system red (patch 0276).
class ActionMenuModel : public ui::SimpleMenuModel {
 public:
  explicit ActionMenuModel(ui::SimpleMenuModel::Delegate* delegate);
  ~ActionMenuModel() override;

  void SetDestructive(int command_id);
  bool IsDestructive(int command_id) const;

  // ui::MenuModel:
  std::optional<ui::ColorId> GetForegroundColorId(size_t index) override;

 private:
  base::flat_set<int> destructive_;
};

// The board's rule: between two separators either every row carries an icon
// or none does. Titles head a group and carry none. Submenus are checked
// too.
bool HasUniformIconGroups(ui::MenuModel& model);

}  // namespace ahoi::menus

#endif  // AHOI_BROWSER_MENUS_MENU_ICONS_H_
