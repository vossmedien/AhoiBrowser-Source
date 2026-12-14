// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/menus/menu_icons.h"

#include <memory>
#include <string>
#include <utility>

#include "base/i18n/break_iterator.h"
#include "base/i18n/case_conversion.h"
#include "cc/paint/paint_flags.h"
#include "ui/base/models/menu_model.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/menus/simple_menu_model.h"

namespace ahoi::menus {
namespace {

constexpr int kIconSize = ui::SimpleMenuModel::kDefaultIconSize;

// The first user-perceived character of `text`, so an emoji or an accented
// initial stays whole.
std::u16string FirstGrapheme(std::u16string_view text) {
  base::i18n::BreakIterator iterator(
      text, base::i18n::BreakIterator::BREAK_CHARACTER);
  if (!iterator.Init() || !iterator.Advance()) {
    return std::u16string(text.substr(0, 1));
  }
  return std::u16string(iterator.GetString());
}

class WorkspaceMark final : public gfx::CanvasImageSource {
 public:
  WorkspaceMark(SkColor color, std::u16string text, bool emoji)
      : gfx::CanvasImageSource(gfx::Size(kIconSize, kIconSize)),
        color_(color),
        text_(std::move(text)),
        emoji_(emoji) {}

  void Draw(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color_);
    canvas->DrawCircle(gfx::PointF(kIconSize / 2.0f, kIconSize / 2.0f),
                       kIconSize / 2.0f, flags);
    if (text_.empty()) {
      return;
    }
    // An initial in a readable tone of the mark; an emoji keeps its colours
    // and gets a little more room.
    const gfx::FontList font = gfx::FontList().DeriveWithSizeDelta(
        (emoji_ ? 10 : 9) - gfx::FontList().GetFontSize());
    const SkColor text_color = color_utils::GetColorWithMaxContrast(color_);
    canvas->DrawStringRectWithFlags(
        text_, emoji_ ? font : font.DeriveWithWeight(gfx::Font::Weight::BOLD),
        text_color, gfx::Rect(0, 0, kIconSize, kIconSize),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const SkColor color_;
  const std::u16string text_;
  const bool emoji_;
};

}  // namespace

ui::ImageModel MenuIcon(const gfx::VectorIcon& icon, SkColor color) {
  return ui::ImageModel::FromImageSkia(
      gfx::CreateVectorIcon(icon, kIconSize, color));
}

ui::ImageModel WorkspaceMenuIcon(std::optional<uint32_t> accent_argb,
                                 std::u16string_view emoji,
                                 std::u16string_view name,
                                 SkColor fallback) {
  const SkColor color =
      accent_argb ? SkColorSetA(static_cast<SkColor>(*accent_argb), 0xff)
                  : fallback;
  const bool has_emoji = !emoji.empty();
  std::u16string text = FirstGrapheme(has_emoji ? emoji : name);
  if (!has_emoji) {
    text = base::i18n::ToUpper(text);
  }
  return ui::ImageModel::FromImageSkia(gfx::ImageSkia(
      std::make_unique<WorkspaceMark>(color, std::move(text), has_emoji),
      gfx::Size(kIconSize, kIconSize)));
}

void SetMenuIcons(ui::SimpleMenuModel& model,
                  SkColor color,
                  base::span<const MenuIconSpec> icons) {
  for (const MenuIconSpec& spec : icons) {
    if (const std::optional<size_t> index =
            model.GetIndexOfCommandId(spec.command_id)) {
      model.SetIcon(*index, MenuIcon(*spec.icon, color));
    }
  }
}

size_t CountFirstLevelRows(ui::MenuModel& model) {
  size_t rows = 0;
  for (size_t index = 0; index < model.GetItemCount(); ++index) {
    const ui::MenuModel::ItemType type = model.GetTypeAt(index);
    if (type != ui::MenuModel::TYPE_SEPARATOR &&
        type != ui::MenuModel::TYPE_TITLE && model.IsVisibleAt(index)) {
      ++rows;
    }
  }
  return rows;
}

ActionMenuModel::ActionMenuModel(ui::SimpleMenuModel::Delegate* delegate)
    : ui::SimpleMenuModel(delegate) {}

ActionMenuModel::~ActionMenuModel() = default;

void ActionMenuModel::SetDestructive(int command_id) {
  destructive_.insert(command_id);
}

bool ActionMenuModel::IsDestructive(int command_id) const {
  return destructive_.contains(command_id);
}

std::optional<ui::ColorId> ActionMenuModel::GetForegroundColorId(
    size_t index) {
  if (GetTypeAt(index) != ui::MenuModel::TYPE_SEPARATOR &&
      IsDestructive(GetCommandIdAt(index))) {
    return ui::kColorSysError;
  }
  return ui::SimpleMenuModel::GetForegroundColorId(index);
}

bool HasUniformIconGroups(ui::MenuModel& model) {
  size_t with_icon = 0;
  size_t without_icon = 0;
  const auto group_ok = [&] { return with_icon == 0 || without_icon == 0; };
  for (size_t index = 0; index < model.GetItemCount(); ++index) {
    switch (model.GetTypeAt(index)) {
      case ui::MenuModel::TYPE_SEPARATOR:
        if (!group_ok()) {
          return false;
        }
        with_icon = without_icon = 0;
        continue;
      case ui::MenuModel::TYPE_TITLE:
        continue;
      case ui::MenuModel::TYPE_SUBMENU:
        if (ui::MenuModel* submenu = model.GetSubmenuModelAt(index);
            submenu && !HasUniformIconGroups(*submenu)) {
          return false;
        }
        break;
      default:
        break;
    }
    if (model.IsVisibleAt(index)) {
      ++(model.GetIconAt(index).IsEmpty() ? without_icon : with_icon);
    }
  }
  return group_ok();
}

}  // namespace ahoi::menus
