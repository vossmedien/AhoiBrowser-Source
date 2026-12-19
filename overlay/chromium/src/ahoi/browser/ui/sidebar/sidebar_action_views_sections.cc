// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {
namespace {

class PageFallbackIconView final : public views::View {
  METADATA_HEADER(PageFallbackIconView, views::View)

 public:
  PageFallbackIconView(bool active, bool new_tab)
      : active_(active), new_tab_(new_tab) {
    GetViewAccessibility().SetIsIgnored(true);
  }

  void SetActive(bool active) {
    if (active_ == active) {
      return;
    }
    active_ = active;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setColor(GetColorProvider()->GetColor(
        active_ ? visual_style::kText : visual_style::kMutedText));
    stroke.setStrokeWidth(1.5f);
    stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    if (new_tab_) {
      const gfx::Point center = GetLocalBounds().CenterPoint();
      canvas->DrawLine(gfx::PointF(center.x() - 4.0f, center.y()),
                       gfx::PointF(center.x() + 4.0f, center.y()), stroke);
      canvas->DrawLine(gfx::PointF(center.x(), center.y() - 4.0f),
                       gfx::PointF(center.x(), center.y() + 4.0f), stroke);
      return;
    }

    const gfx::Point center = GetLocalBounds().CenterPoint();
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(
            vector_icons::kGlobeIcon, 16,
            GetColorProvider()->GetColor(active_ ? visual_style::kText
                                                 : visual_style::kMutedText)),
        center.x() - 8, center.y() - 8);
  }

 private:
  bool active_;
  const bool new_tab_;
};

class TabCloseIconView final : public views::View {
  METADATA_HEADER(TabCloseIconView, views::View)

 public:
  explicit TabCloseIconView(bool active) : active_(active) {
    GetViewAccessibility().SetIsIgnored(true);
  }

  void SetActive(bool active) {
    if (active_ == active) {
      return;
    }
    active_ = active;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    const gfx::Point center = GetLocalBounds().CenterPoint();
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setColor(GetColorProvider()->GetColor(
        active_ ? visual_style::kText : visual_style::kMutedText));
    stroke.setStrokeWidth(1.5f);
    stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    canvas->DrawLine(gfx::PointF(center.x() - 4.0f, center.y() - 4.0f),
                     gfx::PointF(center.x() + 4.0f, center.y() + 4.0f), stroke);
    canvas->DrawLine(gfx::PointF(center.x() + 4.0f, center.y() - 4.0f),
                     gfx::PointF(center.x() - 4.0f, center.y() + 4.0f), stroke);
  }

 private:
  bool active_;
};

BEGIN_METADATA(PageFallbackIconView)
END_METADATA

BEGIN_METADATA(TabCloseIconView)
END_METADATA

class SidebarNewTabRow final : public views::LabelButton {
  METADATA_HEADER(SidebarNewTabRow, views::LabelButton)

 public:
  SidebarNewTabRow(PressedCallback callback, std::u16string name,
                   PrefService* prefs)
      : views::LabelButton(std::move(callback), name) {
    SetImageModel(views::Button::STATE_NORMAL,
                  ui::ImageModel::FromVectorIcon(
                      vector_icons::kAddWeight500CustomIcon,
                      visual_style::kMutedText, visual_style::kSidebarIconSize));
    SetImageLabelSpacing(visual_style::kSidebarNewTabRowIconGap);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetTextColor(views::Button::STATE_NORMAL, visual_style::kMutedText);
    SetTextColor(views::Button::STATE_HOVERED, visual_style::kText);
    SetTextSubpixelRenderingEnabled(false);
    SetTooltipText(name);
    if (prefs && prefs->FindPreference(shortcuts::kShortcutBindingsPref)) {
      observer_.Init(prefs);
      observer_.Add(shortcuts::kShortcutBindingsPref,
                    base::BindRepeating(&SidebarNewTabRow::RefreshShortcut,
                                        base::Unretained(this)));
    }
    RefreshShortcut();
    UpdateSurface();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return {0, appearance::GetSidebarDensityMetricsForView(this).row_height};
  }

  void StateChanged(ButtonState old_state) override {
    views::LabelButton::StateChanged(old_state);
    UpdateSurface();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    views::LabelButton::PaintButtonContents(canvas);
    if (!shortcut_.empty()) {
      const auto bounds = GetMirroredRect(gfx::Rect(
          width() - visual_style::kSidebarTabStatusInset - shortcut_width_,
          0, shortcut_width_, height()));
      canvas->DrawStringRectWithFlags(
          shortcut_, shortcut_font_, GetColorProvider()->GetColor(
              visual_style::kMutedText), bounds, gfx::Canvas::TEXT_ALIGN_CENTER);
    }
  }

 private:
  void RefreshShortcut() {
    shortcut_.clear();
    if (observer_.prefs()) {
      const auto keys = shortcuts::EffectiveAccelerators(
          shortcuts::ReadOverrides(*observer_.prefs()), shortcuts::kCommandBarNewTab);
      if (!keys.empty()) {
        shortcut_ = base::UTF8ToUTF16(shortcuts::ShortcutKeyText(keys.front()));
      }
    }
    shortcut_width_ = gfx::GetStringWidth(shortcut_, shortcut_font_);
    SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(
        0, visual_style::kSidebarNewTabRowLeadingInset, 0,
        visual_style::kSidebarTabStatusInset + shortcut_width_ + 8)));
    SchedulePaint();
  }

  std::u16string shortcut_;
  const gfx::FontList shortcut_font_ = gfx::FontList().DeriveWithSizeDelta(-1);
  int shortcut_width_ = 0;
  PrefChangeRegistrar observer_;

  void UpdateSurface() {
    const bool emphasized =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (!emphasized) {
      SetBackground(nullptr);
      return;
    }
    SetBackground(views::CreateRoundedRectBackground(
        visual_style::kHoverSurface,
        gfx::RoundedCornersF(visual_style::kSidebarTabCornerRadius),
        gfx::Insets::VH(
            appearance::GetSidebarDensityMetricsForView(this)
                .row_vertical_inset,
            visual_style::kSidebarTabRowHorizontalInset)));
  }
};

BEGIN_METADATA(SidebarNewTabRow)
END_METADATA

// Soft, theme-adaptive hairline replacing an opaque separator bar between
// saved and open tabs. Draws a crisp 1-physical-pixel stroke tinted from the
// active surface's ink and feathered gently at both ends so it harmonizes with
// light, dark, translucent glass and space-themed sidebars.
class SidebarDividerHairline final : public views::View {
  METADATA_HEADER(SidebarDividerHairline, views::View)

 public:
  SidebarDividerHairline() {
    SetFlipCanvasOnPaintForRTLUI(true);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& /*available_size*/) const override {
    return gfx::Size(0, 2);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    const ui::ColorProvider* const provider = GetColorProvider();
    if (!provider) {
      return;
    }
    const gfx::RectF bounds(GetLocalBounds());
    if (bounds.width() <= 1.0f || bounds.height() <= 0.0f) {
      return;
    }
    const bool dark_surface =
        color_utils::IsDark(provider->GetColor(visual_style::kChromeSurface));
    const float dsf = std::max(canvas->image_scale(), 1.0f);
    const float thickness = 1.0f / dsf;
    // Align onto a physical pixel row so Retina displays render a crisp 1px
    // hairline rather than a softened 2px bar.
    const float y = std::floor(bounds.CenterPoint().y() * dsf) / dsf;
    const gfx::RectF band(bounds.x(), y, bounds.width(), thickness);

    const std::optional<appearance::SidebarWorkspaceAccentTokens> accent =
        appearance::ResolveSidebarWorkspaceAccentForView(this);
    const float base_opacity =
        accent.has_value()
            ? (dark_surface ? 0.26f : 0.22f)
            : (dark_surface
                   ? visual_style::kSidebarSectionDividerHairlineDarkOpacity
                   : visual_style::kSidebarSectionDividerHairlineLightOpacity);
    // A 1px line at 1x scale covers twice the logical height of a 1px Retina
    // hairline; scale opacity gently on 1x to keep the same optical weight.
    const float opacity = dsf < 1.5f ? base_opacity * 0.75f : base_opacity;

    SkColor4f solid = SkColor4f::FromColor(
        accent.has_value() ? accent->divider_tint
                           : provider->GetColor(visual_style::kText));
    solid.fA = opacity;
    SkColor4f clear = solid;
    clear.fA = 0.0f;
    const SkPoint points[2] = {{band.x(), band.y()},
                               {band.right(), band.y()}};
    const SkColor4f colors[4] = {clear, solid, solid, clear};
    const SkScalar positions[4] = {0.0f, 0.08f, 0.84f, 1.0f};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, 4, SkTileMode::kClamp));
    canvas->sk_canvas()->drawRect(gfx::RectFToSkRect(band), flags);
  }
};

BEGIN_METADATA(SidebarDividerHairline)
END_METADATA

class SidebarSectionActionButton final : public views::LabelButton {
  METADATA_HEADER(SidebarSectionActionButton, views::LabelButton)

 public:
  SidebarSectionActionButton(PressedCallback callback,
                             std::u16string action_name,
                             std::u16string action_tooltip)
      : views::LabelButton(std::move(callback), std::move(action_name)) {
    SetTextColor(views::Button::STATE_NORMAL, visual_style::kMutedText);
    SetTextColor(views::Button::STATE_HOVERED, visual_style::kText);
    SetTextColor(views::Button::STATE_PRESSED, visual_style::kText);
    // An arrow down, as tabs are cleared away (#114), from the Material icon
    // set the menus use (#110), in the text's colours.
    SetImageModel(views::Button::STATE_NORMAL,
                  ui::ImageModel::FromVectorIcon(
                      vector_icons::kArrowDownwardIcon,
                      visual_style::kMutedText,
                      visual_style::kSidebarSectionActionIconSize));
    SetImageModel(views::Button::STATE_HOVERED,
                  ui::ImageModel::FromVectorIcon(
                      vector_icons::kArrowDownwardIcon, visual_style::kText,
                      visual_style::kSidebarSectionActionIconSize));
    SetImageModel(views::Button::STATE_PRESSED,
                  ui::ImageModel::FromVectorIcon(
                      vector_icons::kArrowDownwardIcon, visual_style::kText,
                      visual_style::kSidebarSectionActionIconSize));
    SetImageLabelSpacing(visual_style::kSidebarSectionActionIconSpacing);
    SetTextSubpixelRenderingEnabled(false);
    SetLabelStyle(views::style::STYLE_CAPTION);
    SetTooltipText(std::move(action_tooltip));
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(
        visual_style::kSidebarSectionDividerActionVerticalInset,
        visual_style::kSidebarSectionDividerActionHorizontalInset)));
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    UpdatePresentation();
  }

  void StateChanged(ButtonState old_state) override {
    views::LabelButton::StateChanged(old_state);
    UpdatePresentation();
  }

  void OnFocus() override {
    views::LabelButton::OnFocus();
    UpdatePresentation();
  }

  void OnBlur() override {
    views::LabelButton::OnBlur();
    UpdatePresentation();
  }

 private:
  void UpdatePresentation() {
    const bool hovered_or_pressed =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const bool emphasized = hovered_or_pressed || HasFocus();
    layer()->SetOpacity(
        emphasized ? 1.0f
                   : visual_style::kSidebarSectionDividerActionRestingOpacity);
    if (!hovered_or_pressed) {
      SetBackground(nullptr);
      return;
    }
    SetBackground(views::CreateRoundedRectBackground(
        visual_style::kHoverSurface,
        gfx::RoundedCornersF(
            visual_style::kSidebarSectionDividerActionCornerRadius)));
  }
};

BEGIN_METADATA(SidebarSectionActionButton)
END_METADATA

class SidebarSectionDividerView final : public views::View {
  METADATA_HEADER(SidebarSectionDividerView, views::View)

 public:
  explicit SidebarSectionDividerView(bool has_section_name)
      : has_section_name_(has_section_name) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& /*available_size*/) const override {
    const int height =
        appearance::GetSidebarDensityMetricsForView(this)
            .section_divider_height;
    return gfx::Size(
        0, has_section_name_
               ? height - visual_style::kSidebarSectionDividerBottomInset
               : height);
  }

 private:
  const bool has_section_name_;
};

BEGIN_METADATA(SidebarSectionDividerView)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateSidebarNewTabRow(
    views::Button::PressedCallback callback,
    std::u16string name,
    PrefService* prefs) {
  return std::make_unique<SidebarNewTabRow>(std::move(callback),
                                            std::move(name), prefs);
}

std::unique_ptr<views::View> CreateSidebarSectionDivider(
    views::Button::PressedCallback callback,
    std::u16string action_name,
    std::u16string section_name,
    std::u16string action_tooltip) {
  const bool has_section_name = !section_name.empty();
  auto divider = std::make_unique<SidebarSectionDividerView>(has_section_name);
  const gfx::Insets insets =
      has_section_name
          ? gfx::Insets::VH(
                0, visual_style::kSidebarSectionDividerHorizontalInset)
          : gfx::Insets::TLBR(
                0, visual_style::kSidebarSectionDividerHorizontalInset,
                visual_style::kSidebarSectionDividerBottomInset,
                visual_style::kSidebarSectionDividerHorizontalInset);
  auto* layout = divider->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, insets,
      visual_style::kSidebarSectionDividerSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  if (!has_section_name) {
    auto* hairline =
        divider->AddChildView(std::make_unique<SidebarDividerHairline>());
    layout->SetFlexForView(hairline, 1);
  } else {
    auto* label = divider->AddChildView(
        CreateSidebarSectionLabel(std::move(section_name)));
    layout->SetFlexForView(label, 1);
  }

  if (action_tooltip.empty()) {
    action_tooltip = action_name;
  }
  divider->AddChildView(std::make_unique<SidebarSectionActionButton>(
      std::move(callback), std::move(action_name), std::move(action_tooltip)));
  return divider;
}

std::unique_ptr<views::View> CreateSidebarSectionLabel(std::u16string name) {
  auto label = std::make_unique<views::Label>(std::move(name));
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(visual_style::kMutedText);
  label->SetFontList(label->font_list().DeriveWithSizeDelta(-1));
  label->SetSubpixelRenderingEnabled(false);
  label->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::VH(0, visual_style::kSidebarSectionDividerHorizontalInset)));
  label->SetPreferredSize(
      gfx::Size(0, visual_style::kSidebarSectionDividerHeight -
                       visual_style::kSidebarSectionDividerBottomInset));
  return label;
}

std::unique_ptr<views::View> CreatePageFallbackIconView(bool active,
                                                        bool new_tab) {
  return std::make_unique<PageFallbackIconView>(active, new_tab);
}

void SetPageFallbackIconActive(views::View* view, bool active) {
  if (auto* icon = views::AsViewClass<PageFallbackIconView>(view)) {
    icon->SetActive(active);
  }
}

std::unique_ptr<views::View> CreateTabCloseIconView(bool active) {
  return std::make_unique<TabCloseIconView>(active);
}

void SetTabCloseIconActive(views::View* view, bool active) {
  if (auto* icon = views::AsViewClass<TabCloseIconView>(view)) {
    icon->SetActive(active);
  }
}

}  // namespace ahoi::sidebar
