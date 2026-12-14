// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/workspace_theme_editor_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/themes/space_theme_resolver.h"
#include "ahoi/browser/ui/appearance/opaque_palette.h"
#include "ahoi/browser/ui/appearance/space_theme_background.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "cc/paint/paint_flags.h"
#include "chrome/grit/generated_resources.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_class_properties.h"

namespace ahoi::sidebar {

namespace {

constexpr int kSlotSize = 28;
constexpr float kSlotRadius = 7.0f;
constexpr int kRowSpacing = 4;
constexpr int kPreviewHeight = 56;
constexpr int kPreviewWidth = 120;
constexpr float kPreviewRadius = 8.0f;
constexpr int kSliderWidth = 160;

// The palette shared with group colours (sidebar_action_views.h).
constexpr std::array<SkColor, 6> kPalette = {
    visual_style::kUserAccentRed,   visual_style::kUserAccentOrange,
    visual_style::kUserAccentYellow, visual_style::kUserAccentGreen,
    visual_style::kUserAccentBlue,  visual_style::kUserAccentViolet,
};
constexpr std::array<int, 6> kPaletteNames = {
    IDS_AHOI_GROUP_COLOR_RED,   IDS_AHOI_GROUP_COLOR_ORANGE,
    IDS_AHOI_GROUP_COLOR_YELLOW, IDS_AHOI_GROUP_COLOR_GREEN,
    IDS_AHOI_GROUP_COLOR_BLUE,  IDS_AHOI_GROUP_COLOR_VIOLET,
};

std::u16string Text(std::u16string_view german, std::u16string_view english) {
  return std::u16string(base::StartsWith(base::i18n::GetConfiguredLocale(),
                                         "de",
                                         base::CompareCase::INSENSITIVE_ASCII)
                            ? german
                            : english);
}

std::u16string SlotName(size_t slot) {
  return Text(u"Farbe ", u"Colour ") + base::NumberToString16(slot + 1);
}

views::Label* AddMutedLabel(views::View* parent, std::u16string text) {
  auto* label =
      parent->AddChildView(std::make_unique<views::Label>(std::move(text)));
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(visual_style::kMutedText);
  return label;
}

std::unique_ptr<views::View> CreateRow() {
  auto row = std::make_unique<views::View>();
  row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), kRowSpacing,
      /*collapse_margins_spacing=*/false));
  static_cast<views::BoxLayout*>(row->GetLayoutManager())
      ->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  return row;
}

// One colour of the theme; the active one carries the accent ring.
class SpaceThemeSlotButton final : public views::Button {
  METADATA_HEADER(SpaceThemeSlotButton, views::Button)

 public:
  explicit SpaceThemeSlotButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetHasInkDropActionOnClick(false);
    SetPreferredSize(gfx::Size(kSlotSize, kSlotSize));
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
  }
  SpaceThemeSlotButton(const SpaceThemeSlotButton&) = delete;
  SpaceThemeSlotButton& operator=(const SpaceThemeSlotButton&) = delete;
  ~SpaceThemeSlotButton() override = default;

  void SetSlot(SkColor color, bool active, std::u16string name) {
    color_ = color;
    active_ = active;
    SetAccessibleName(name);
    SetTooltipText(name);
    GetViewAccessibility().SetCheckedState(
        active ? ax::mojom::CheckedState::kTrue
               : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF swatch(GetLocalBounds());
    swatch.Inset(gfx::InsetsF(3.0f));
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(color_);
    canvas->DrawRoundRect(swatch, kSlotRadius, fill);

    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(active_ ? 2.0f : 1.0f);
    outline.setColor(GetColorProvider()->GetColor(
        active_ ? visual_style::kAccent : visual_style::kDivider));
    swatch.Inset(active_ ? -1.0f : 0.5f);
    canvas->DrawRoundRect(swatch, kSlotRadius + (active_ ? 1.0f : 0.0f),
                          outline);
  }

 private:
  SkColor color_ = SK_ColorTRANSPARENT;
  bool active_ = false;
};

BEGIN_METADATA(SpaceThemeSlotButton)
END_METADATA

// The sidebar surface of one appearance with the resolved gradient behind a
// sample row, from the same opaque palette the ColorMixer maps (V8-AK1).
class SpaceThemePreview final : public views::View {
  METADATA_HEADER(SpaceThemePreview, views::View)

 public:
  explicit SpaceThemePreview(bool dark) : dark_(dark) {
    const appearance::OpaquePalette& palette =
        appearance::GetOpaquePalette(dark_);
    SetPreferredSize(gfx::Size(kPreviewWidth, kPreviewHeight));
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 10), 2));
    auto* caption = AddChildView(std::make_unique<views::Label>(
        dark_ ? Text(u"Dunkel", u"Dark") : Text(u"Hell", u"Light")));
    caption->SetSubpixelRenderingEnabled(false);
    caption->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    caption->SetEnabledColor(palette.secondary_text);
    auto* row = AddChildView(
        std::make_unique<views::Label>(Text(u"Zeile Aa", u"Row Aa")));
    row->SetSubpixelRenderingEnabled(false);
    row->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    row->SetEnabledColor(palette.primary_text);
    GetViewAccessibility().SetIsIgnored(true);
  }
  SpaceThemePreview(const SpaceThemePreview&) = delete;
  SpaceThemePreview& operator=(const SpaceThemePreview&) = delete;
  ~SpaceThemePreview() override = default;

  void SetTheme(std::optional<themes::SpaceTheme> theme) {
    const appearance::OpaquePalette& palette =
        appearance::GetOpaquePalette(dark_);
    resolved_ = theme.has_value()
                    ? themes::ResolveSpaceTheme(
                          *theme,
                          {.background = palette.frame,
                           .primary_text = palette.primary_text,
                           .secondary_text = palette.secondary_text},
                          /*high_contrast=*/false)
                    : std::nullopt;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(appearance::GetOpaquePalette(dark_).frame);
    canvas->DrawRoundRect(bounds, kPreviewRadius, fill);
    if (resolved_.has_value()) {
      appearance::PaintSpaceTheme(canvas, bounds, kPreviewRadius, *resolved_,
                                  1.0f);
    }
    views::View::OnPaint(canvas);
  }

 private:
  const bool dark_;
  std::optional<themes::ResolvedSpaceTheme> resolved_;
};

BEGIN_METADATA(SpaceThemePreview)
END_METADATA

}  // namespace

WorkspaceThemeEditorView::WorkspaceThemeEditorView(
    const std::optional<themes::SpaceTheme>& theme,
    std::optional<uint32_t> accent_argb)
    : draft_(theme, accent_argb) {
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kDialogLabelSpacing));
  static_cast<views::BoxLayout*>(GetLayoutManager())
      ->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kStart);

  AddMutedLabel(this, Text(u"Farben", u"Colours"));

  auto slots = CreateRow();
  for (size_t slot = 0; slot < slot_buttons_.size(); ++slot) {
    slot_buttons_[slot] =
        slots->AddChildView(std::make_unique<SpaceThemeSlotButton>(
            base::BindRepeating(&WorkspaceThemeEditorView::SelectSlot,
                                base::Unretained(this), slot)));
  }
  add_button_ = slots->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&WorkspaceThemeEditorView::AddColor,
                          base::Unretained(this)),
      Text(u"+ Farbe", u"+ Colour")));
  AddChildView(std::move(slots));

  auto palette = CreateRow();
  const auto add_swatch = [&](std::optional<uint32_t> color, int name_id) {
    views::Button* button = palette->AddChildView(CreateGroupColorSwatchButton(
        base::BindRepeating(&WorkspaceThemeEditorView::PickColor,
                            base::Unretained(this), color),
        color, l10n_util::GetStringUTF16(name_id)));
    palette_buttons_.emplace_back(button, color);
  };
  add_swatch(std::nullopt, IDS_AHOI_GROUP_COLOR_NONE);
  static_assert(kPalette.size() == kPaletteNames.size());
  for (size_t i = 0; i < kPalette.size(); ++i) {
    add_swatch(kPalette[i], kPaletteNames[i]);
  }
  AddChildView(std::move(palette));

  views::Label* hint = AddMutedLabel(
      this, Text(u"Farbe 1 ist der Akzent des Space. Ab zwei Farben färbt ein "
                 u"Verlauf die Seitenleiste von oben nach unten.",
                 u"Colour 1 is the Space's accent. From two colours on, a "
                 u"gradient tints the sidebar from top to bottom."));
  hint->SetMultiLine(true);
  hint->SetMaximumWidth(2 * kPreviewWidth + kRowSpacing * 2);

  auto grain = CreateRow();
  grain_label_ = AddMutedLabel(grain.get(), std::u16string());
  grain_slider_ = grain->AddChildView(std::make_unique<views::Slider>(this));
  grain_slider_->SetPreferredSize(gfx::Size(kSliderWidth, kSlotSize));
  grain_slider_->GetViewAccessibility().SetName(Text(u"Körnung", u"Grain"));
  AddChildView(std::move(grain));

  auto previews = CreateRow();
  previews_[0] =
      previews->AddChildView(std::make_unique<SpaceThemePreview>(false));
  previews_[1] =
      previews->AddChildView(std::make_unique<SpaceThemePreview>(true));
  AddChildView(std::move(previews));

  Update();
}

WorkspaceThemeEditorView::~WorkspaceThemeEditorView() = default;

views::Button* WorkspaceThemeEditorView::slot_button_for_testing(
    size_t slot) const {
  return slot < slot_buttons_.size() ? slot_buttons_[slot].get() : nullptr;
}

views::Button* WorkspaceThemeEditorView::palette_button_for_testing(
    size_t index) const {
  return index < palette_buttons_.size() ? palette_buttons_[index].first.get()
                                         : nullptr;
}

void WorkspaceThemeEditorView::SliderValueChanged(
    views::Slider* sender,
    float value,
    float old_value,
    views::SliderChangeReason reason) {
  if (sender != grain_slider_ ||
      reason != views::SliderChangeReason::kByUser) {
    return;
  }
  draft_.SetGrainPercent(static_cast<int>(
      std::lround(value * themes::kMaxSpaceThemeGrainPercent)));
  Update();
}

void WorkspaceThemeEditorView::SelectSlot(size_t slot) {
  draft_.SelectSlot(slot);
  Update();
}

void WorkspaceThemeEditorView::PickColor(std::optional<uint32_t> color) {
  draft_.Pick(color.has_value() ? std::optional<SkColor>(*color)
                                : std::nullopt);
  Update();
}

void WorkspaceThemeEditorView::AddColor() {
  // The first palette colour the theme does not use yet.
  const auto& colors = draft_.colors();
  const auto next = std::ranges::find_if(kPalette, [&](SkColor color) {
    return std::ranges::find(colors, color) == colors.end();
  });
  draft_.AddColor(next != kPalette.end() ? *next : kPalette[0]);
  Update();
}

void WorkspaceThemeEditorView::Update() {
  const std::vector<SkColor>& colors = draft_.colors();
  for (size_t slot = 0; slot < slot_buttons_.size(); ++slot) {
    auto* button = static_cast<SpaceThemeSlotButton*>(slot_buttons_[slot].get());
    const bool shown = slot < colors.size();
    button->SetVisible(shown);
    if (shown) {
      button->SetSlot(colors[slot], slot == draft_.active_slot(),
                      SlotName(slot));
    }
  }
  add_button_->SetVisible(draft_.CanAddColor());

  const std::optional<uint32_t> active_color =
      colors.empty() ? std::nullopt
                     : std::optional<uint32_t>(colors[draft_.active_slot()]);
  for (auto& [button, color] : palette_buttons_) {
    SetGroupColorSwatchSelected(button, color == active_color);
  }

  // Grain only shows on a gradient.
  const bool gradient = colors.size() >= 2;
  grain_slider_->SetEnabled(gradient);
  // Only move the slider when it shows another grain, so a drag never sets
  // its own value from inside its listener.
  if (std::lround(grain_slider_->GetValue() *
                  themes::kMaxSpaceThemeGrainPercent) !=
      draft_.grain_percent()) {
    grain_slider_->SetValue(static_cast<float>(draft_.grain_percent()) /
                            themes::kMaxSpaceThemeGrainPercent);
  }
  grain_label_->SetText(
      Text(u"Körnung: ", u"Grain: ") +
      (draft_.grain_percent() == 0
           ? Text(u"aus", u"off")
           : base::NumberToString16(draft_.grain_percent()) + u" %"));

  const std::optional<themes::SpaceTheme> theme = draft_.ToTheme();
  for (const raw_ptr<views::View>& preview : previews_) {
    static_cast<SpaceThemePreview*>(preview.get())->SetTheme(theme);
  }
  PreferredSizeChanged();
}

BEGIN_METADATA(WorkspaceThemeEditorView)
END_METADATA

}  // namespace ahoi::sidebar
