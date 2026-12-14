// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_STYLE_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_STYLE_H_

#include <memory>
#include <optional>
#include <string>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"

namespace gfx {
class Canvas;
}

namespace ui {
class ColorProvider;
}

namespace views {
class Background;
}

namespace ahoi {

// The command bar's colour roles (design "Befehlsleiste – Vorschau rechts",
// 8 November 2026). In dark appearance every role resolves to the mockup's
// exact value; in light appearance (and for roles without a mockup value) it
// resolves to the semantic visual_style role, so light, the user's main
// colour and Increase Contrast stay with the ColorProvider.
//
// The Ahoi ColorIds (kColorAhoi*) are declared in Chromium's
// chrome_color_id.h, which is patched outside this tree, so these roles are
// resolved here against the active ColorProvider instead.
enum class CommandBarColor {
  // Panel and preview card surface: #232529.
  kPanel,
  // Input field and preview thumbnail area: #2c2e33.
  kInputFill,
  // Primary text, website and verbatim titles, selected titles: #f2f2f4.
  kText,
  // Titles of tabs, saved pages and history: #ececef.
  kLocalTitle,
  // Titles of the engine's query suggestions: #dcdde1.
  kQueryText,
  // Second lines, trailing kind labels, footer hints: #a7a9b0.
  kMutedText,
  // Group headers: #9a9ca3.
  kSectionText,
  // The hairline between the web and the local group: #3a3d43.
  kDivider,
  // The hairline above the footer hints: #34373d.
  kFooterDivider,
  // A hovered row: #34373d.
  kHover,
  // The selected row: #2f8cff at 0x26 alpha, inset 1 px #2f8cff at 0x66.
  kSelectedFill,
  kSelectedBorder,
  // Trailing label of the search for the typed text and the ↵ keycap:
  // #c9d6ff on a #6e8fd6 outline.
  kAcceptText,
  kKeycapBorder,
  // The preview card's address line: #9cc3ff.
  kAddress,
  // The round disc behind an engine icon: white.
  kIconDisc,
  // The live active tab's title and marker (no mockup value).
  kActiveTabAccent,
  // The resting surface of the live active tab's row (no mockup value).
  kActiveTabSurface,
};

// Whether `provider` paints dark appearance (the mockup palette applies).
bool IsCommandBarDarkAppearance(const ui::ColorProvider& provider);

// The mockup value of `color`, or nullopt for roles that follow the
// semantic colour in both appearances.
std::optional<SkColor> GetCommandBarDarkColor(CommandBarColor color);

// `color` for the appearance `provider` paints.
SkColor ResolveCommandBarColor(const ui::ColorProvider& provider,
                               CommandBarColor color);

// A font of `size` px and `weight` derived from the default UI font.
gfx::FontList CommandBarFont(int size, gfx::Font::Weight weight);

// A rounded surface whose colours are resolved at paint time. `fill` and
// `stroke` are optional; the stroke is one pixel wide and lies inside the
// bounds, like a CSS inset box-shadow.
std::unique_ptr<views::Background> CreateCommandBarSurface(
    std::optional<CommandBarColor> fill,
    float corner_radius,
    std::optional<CommandBarColor> stroke = std::nullopt);

// A label in a command bar colour role, re-resolved on every theme change.
// Hidden from accessibility: rows and cards announce their own text.
class CommandBarLabel final : public views::Label {
  METADATA_HEADER(CommandBarLabel, views::Label)

 public:
  CommandBarLabel(std::u16string text,
                  CommandBarColor color,
                  int font_size,
                  gfx::Font::Weight weight = gfx::Font::Weight::NORMAL);
  CommandBarLabel(const CommandBarLabel&) = delete;
  CommandBarLabel& operator=(const CommandBarLabel&) = delete;
  ~CommandBarLabel() override;

  void SetCommandBarColor(CommandBarColor color);
  CommandBarColor command_bar_color() const { return color_; }

  // views::View:
  void OnThemeChanged() override;

 private:
  void ApplyColor();

  CommandBarColor color_;
};

// A one-pixel hairline in `color` with `margins` around it.
class CommandBarDivider final : public views::View {
  METADATA_HEADER(CommandBarDivider, views::View)

 public:
  CommandBarDivider(CommandBarColor color, const gfx::Insets& margins);
  CommandBarDivider(const CommandBarDivider&) = delete;
  CommandBarDivider& operator=(const CommandBarDivider&) = delete;
  ~CommandBarDivider() override;

  CommandBarColor color() const { return color_; }
  const gfx::Insets& margins() const { return margins_; }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

 private:
  const CommandBarColor color_;
  const gfx::Insets margins_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_STYLE_H_
