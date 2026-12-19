// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_style.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/visual_style.h"
#include "cc/paint/paint_flags.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/style/typography.h"

namespace ahoi {

namespace {

// The semantic colour a role follows outside the mockup palette, with an
// optional alpha applied on top.
struct SemanticColor {
  ui::ColorId id;
  std::optional<SkAlpha> alpha;
};

SemanticColor GetSemanticColor(CommandBarColor color) {
  switch (color) {
    case CommandBarColor::kPanel:
      return {ui::kColorSysSurface, std::nullopt};
    case CommandBarColor::kInputFill:
    case CommandBarColor::kIconDisc:
    case CommandBarColor::kActiveTabSurface:
      return {visual_style::kRaisedSurface, std::nullopt};
    case CommandBarColor::kText:
    case CommandBarColor::kLocalTitle:
    case CommandBarColor::kQueryText:
      return {visual_style::kText, std::nullopt};
    case CommandBarColor::kMutedText:
    case CommandBarColor::kSectionText:
      return {visual_style::kMutedText, std::nullopt};
    case CommandBarColor::kDivider:
    case CommandBarColor::kFooterDivider:
      return {visual_style::kDivider, std::nullopt};
    case CommandBarColor::kHover:
      return {visual_style::kHoverSurface, std::nullopt};
    case CommandBarColor::kSelectedFill:
      return {visual_style::kSelectedSurface, std::nullopt};
    case CommandBarColor::kSelectedBorder:
      return {visual_style::kAccent, SkAlpha{0x66}};
    case CommandBarColor::kKeycapBorder:
      return {visual_style::kAccent, SkAlpha{0x99}};
    case CommandBarColor::kAcceptText:
    case CommandBarColor::kAddress:
    case CommandBarColor::kActiveTabAccent:
      return {visual_style::kAccent, std::nullopt};
  }
  return {visual_style::kText, std::nullopt};
}

// Paints a rounded rectangle in command bar colour roles.
class CommandBarSurface final : public views::Background {
 public:
  CommandBarSurface(std::optional<CommandBarColor> fill,
                    float corner_radius,
                    std::optional<CommandBarColor> stroke)
      : fill_(fill), stroke_(stroke), corner_radius_(corner_radius) {}
  CommandBarSurface(const CommandBarSurface&) = delete;
  CommandBarSurface& operator=(const CommandBarSurface&) = delete;
  ~CommandBarSurface() override = default;

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* const provider = view->GetColorProvider();
    if (!provider) {
      return;
    }
    const gfx::RectF bounds(view->GetLocalBounds());
    if (fill_.has_value()) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setStyle(cc::PaintFlags::kFill_Style);
      flags.setColor(ResolveCommandBarColor(*provider, *fill_));
      canvas->DrawRoundRect(bounds, corner_radius_, flags);
    }
    if (stroke_.has_value()) {
      // A one-pixel line centred half a pixel inside the edge.
      gfx::RectF inset = bounds;
      inset.Inset(0.5f);
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1.0f);
      flags.setColor(ResolveCommandBarColor(*provider, *stroke_));
      canvas->DrawRoundRect(inset, std::max(0.0f, corner_radius_ - 0.5f),
                            flags);
    }
  }

  void OnViewThemeChanged(views::View* view) override { view->SchedulePaint(); }

  std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
    return gfx::RoundedCornersF(corner_radius_);
  }

 private:
  const std::optional<CommandBarColor> fill_;
  const std::optional<CommandBarColor> stroke_;
  const float corner_radius_;
};

}  // namespace

bool IsCommandBarDarkAppearance(const ui::ColorProvider& provider) {
  return color_utils::IsDark(provider.GetColor(ui::kColorSysSurface));
}

std::optional<SkColor> GetCommandBarDarkColor(CommandBarColor color) {
  switch (color) {
    case CommandBarColor::kPanel:
      return SkColorSetRGB(0x27, 0x26, 0x31);
    case CommandBarColor::kInputFill:
      return SkColorSetRGB(0x31, 0x30, 0x3A);
    case CommandBarColor::kText:
      return SkColorSetRGB(0xF3, 0xF2, 0xF7);
    case CommandBarColor::kLocalTitle:
      return SkColorSetRGB(0xEB, 0xEA, 0xF0);
    case CommandBarColor::kQueryText:
      return SkColorSetRGB(0xDA, 0xD9, 0xE0);
    case CommandBarColor::kMutedText:
      return SkColorSetRGB(0xAE, 0xAD, 0xB7);
    case CommandBarColor::kSectionText:
      return SkColorSetRGB(0x93, 0x92, 0x9D);
    case CommandBarColor::kDivider:
      return SkColorSetRGB(0x46, 0x45, 0x50);
    case CommandBarColor::kFooterDivider:
    case CommandBarColor::kHover:
      return SkColorSetRGB(0x3E, 0x3D, 0x47);
    case CommandBarColor::kSelectedFill:
      return SkColorSetARGB(0x2E, 0xA5, 0x9A, 0xEA);
    case CommandBarColor::kSelectedBorder:
      return SkColorSetARGB(0x75, 0xA5, 0x9A, 0xEA);
    case CommandBarColor::kAcceptText:
      return SkColorSetRGB(0xDE, 0xD9, 0xFF);
    case CommandBarColor::kKeycapBorder:
      return SkColorSetRGB(0x8F, 0x87, 0xC5);
    case CommandBarColor::kAddress:
      return SkColorSetRGB(0xB4, 0xAF, 0xFF);
    case CommandBarColor::kIconDisc:
      return SK_ColorWHITE;
    case CommandBarColor::kActiveTabAccent:
    case CommandBarColor::kActiveTabSurface:
      return std::nullopt;
  }
  return std::nullopt;
}

SkColor ResolveCommandBarColor(const ui::ColorProvider& provider,
                               CommandBarColor color) {
  if (IsCommandBarDarkAppearance(provider)) {
    if (const std::optional<SkColor> dark = GetCommandBarDarkColor(color)) {
      return *dark;
    }
  }
  const SemanticColor semantic = GetSemanticColor(color);
  const SkColor resolved = provider.GetColor(semantic.id);
  return semantic.alpha.has_value() ? SkColorSetA(resolved, *semantic.alpha)
                                    : resolved;
}

gfx::FontList CommandBarFont(int size, gfx::Font::Weight weight) {
  const gfx::FontList base;
  return base.DeriveWithSizeDelta(size - base.GetFontSize())
      .DeriveWithWeight(weight);
}

std::unique_ptr<views::Background> CreateCommandBarSurface(
    std::optional<CommandBarColor> fill,
    float corner_radius,
    std::optional<CommandBarColor> stroke) {
  return std::make_unique<CommandBarSurface>(fill, corner_radius, stroke);
}

CommandBarLabel::CommandBarLabel(std::u16string text,
                                 CommandBarColor color,
                                 int font_size,
                                 gfx::Font::Weight weight)
    : views::Label(std::move(text),
                   views::style::CONTEXT_LABEL,
                   views::style::STYLE_PRIMARY),
      color_(color) {
  SetSubpixelRenderingEnabled(false);
  SetFontList(CommandBarFont(font_size, weight));
  SetHorizontalAlignment(gfx::ALIGN_LEFT);
  SetElideBehavior(gfx::ELIDE_TAIL);
  GetViewAccessibility().SetIsIgnored(true);
}

CommandBarLabel::~CommandBarLabel() = default;

void CommandBarLabel::SetCommandBarColor(CommandBarColor color) {
  if (color_ == color) {
    return;
  }
  color_ = color;
  ApplyColor();
}

void CommandBarLabel::OnThemeChanged() {
  views::Label::OnThemeChanged();
  ApplyColor();
}

void CommandBarLabel::ApplyColor() {
  if (const ui::ColorProvider* const provider = GetColorProvider()) {
    SetEnabledColor(ResolveCommandBarColor(*provider, color_));
  }
}

BEGIN_METADATA(CommandBarLabel)
END_METADATA

CommandBarDivider::CommandBarDivider(CommandBarColor color,
                                     const gfx::Insets& margins)
    : color_(color), margins_(margins) {
  SetPreferredSize(gfx::Size(margins_.width(), margins_.height() + 1));
  SetCanProcessEventsWithinSubtree(false);
  GetViewAccessibility().SetIsIgnored(true);
}

CommandBarDivider::~CommandBarDivider() = default;

void CommandBarDivider::OnPaint(gfx::Canvas* canvas) {
  views::View::OnPaint(canvas);
  const ui::ColorProvider* const provider = GetColorProvider();
  if (!provider) {
    return;
  }
  gfx::Rect line = GetLocalBounds();
  line.Inset(margins_);
  line.set_height(1);
  canvas->FillRect(line, ResolveCommandBarColor(*provider, color_));
}

void CommandBarDivider::OnThemeChanged() {
  views::View::OnThemeChanged();
  SchedulePaint();
}

BEGIN_METADATA(CommandBarDivider)
END_METADATA

}  // namespace ahoi
