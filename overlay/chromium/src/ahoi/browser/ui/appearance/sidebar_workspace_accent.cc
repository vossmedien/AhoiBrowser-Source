// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>

#include "ahoi/browser/themes/oklab.h"
#include "ahoi/browser/ui/visual_style.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/background.h"
#include "ui/views/view.h"

namespace ahoi::appearance {
namespace {

constexpr float kMinimumTextContrast = 4.5f;
constexpr float kMinimumUiComponentContrast = 3.0f;
constexpr SkColor kDeepBadgeInk = SkColorSetRGB(0x0F, 0x17, 0x1C);

// Stored as positive 24-bit RGB (0..0xFFFFFF) with -1 meaning unset.
DEFINE_UI_CLASS_PROPERTY_KEY(int, kWorkspaceAccentRgbKey, -1)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kWorkspaceHighContrastKey, -1)

void SchedulePaintSubtree(views::View* view) {
  view->SchedulePaint();
  for (views::View* child : view->children()) {
    SchedulePaintSubtree(child);
  }
}

SkColor ResolveBadgeForeground(SkColor badge_fill) {
  const SkColor opaque_fill = SkColorSetA(badge_fill, SK_AlphaOPAQUE);
  const float white_contrast =
      color_utils::GetContrastRatio(SK_ColorWHITE, opaque_fill);
  const float ink_contrast =
      color_utils::GetContrastRatio(kDeepBadgeInk, opaque_fill);
  if (white_contrast >= kMinimumTextContrast &&
      white_contrast >= ink_contrast) {
    return SK_ColorWHITE;
  }
  if (ink_contrast >= kMinimumTextContrast) {
    return kDeepBadgeInk;
  }
  return color_utils::BlendForMinContrast(kDeepBadgeInk, opaque_fill,
                                          SK_ColorBLACK, kMinimumTextContrast)
      .color;
}

SkColor ResolveLuminousAccent(SkColor raw_accent,
                              SkColor adapted_accent,
                              SkColor surface_bg,
                              bool dark_surface) {
  if (dark_surface && raw_accent == visual_style::kDefaultAccent) {
    return visual_style::kDefaultAccentDark;
  }
  const themes::OkLab lab = themes::SkColorToOkLab(adapted_accent);
  const float target_l = dark_surface ? 0.72f : 0.48f;
  const float max_chroma = dark_surface ? 0.14f : 0.13f;
  const SkColor ring = themes::OkLabToSkColor(
      themes::LimitOkLabChroma({target_l, lab.a, lab.b}, max_chroma));
  if (color_utils::GetContrastRatio(ring, surface_bg) >=
      kMinimumUiComponentContrast) {
    return ring;
  }
  return color_utils::BlendForMinContrast(
             ring, surface_bg, dark_surface ? SK_ColorWHITE : SK_ColorBLACK,
             kMinimumUiComponentContrast)
      .color;
}

bool MeetsTextContrast(SkColor surface,
                       SkColor primary_text,
                       SkColor muted_text) {
  const SkColor opaque_surface = SkColorSetA(surface, SK_AlphaOPAQUE);
  return color_utils::GetContrastRatio(
             SkColorSetA(primary_text, SK_AlphaOPAQUE), opaque_surface) >=
             kMinimumTextContrast &&
         color_utils::GetContrastRatio(SkColorSetA(muted_text, SK_AlphaOPAQUE),
                                       opaque_surface) >= kMinimumTextContrast;
}

SkColor ResolveActivePillFill(SkColor adapted_accent,
                              SkColor selected_surface,
                              SkColor primary_text,
                              SkColor muted_text,
                              bool dark_surface) {
  const SkColor opaque_selected = SkColorSetA(selected_surface, SK_AlphaOPAQUE);
  const themes::OkLab accent_lab = themes::SkColorToOkLab(adapted_accent);
  const themes::OkLab selected_lab = themes::SkColorToOkLab(opaque_selected);
  float lightness = dark_surface ? std::clamp(selected_lab.l, 0.34f, 0.39f)
                                 : std::clamp(selected_lab.l, 0.98f, 0.99f);
  float max_chroma = dark_surface ? 0.020f : 0.012f;
  const float safe_direction = dark_surface ? -1.0f : 1.0f;

  for (int step = 0; step <= 16; ++step) {
    const SkColor candidate = themes::OkLabToSkColor(themes::LimitOkLabChroma(
        {lightness, accent_lab.a, accent_lab.b}, max_chroma));
    if (MeetsTextContrast(candidate, primary_text, muted_text)) {
      return candidate;
    }
    lightness = std::clamp(lightness + safe_direction * 0.02f, 0.0f, 1.0f);
    max_chroma *= 0.85f;
  }
  return opaque_selected;
}

void DrawRoundedSurface(gfx::Canvas* canvas,
                        const gfx::RectF& bounds,
                        float corner_radius,
                        SkColor fill_color,
                        SkColor border_color) {
  if (bounds.IsEmpty()) {
    return;
  }
  if (SkColorGetA(fill_color) > 0u) {
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(fill_color);
    canvas->DrawRoundRect(bounds, corner_radius, fill);
  }
  if (SkColorGetA(border_color) > 0u) {
    gfx::RectF stroke_bounds = bounds;
    stroke_bounds.Inset(0.5f);
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    stroke.setStrokeWidth(1.0f);
    stroke.setColor(border_color);
    canvas->DrawRoundRect(stroke_bounds, std::max(0.0f, corner_radius - 0.5f),
                          stroke);
  }
}

class RoundedSurfaceBackground final : public views::Background {
 public:
  RoundedSurfaceBackground(SkColor fill_color,
                           SkColor border_color,
                           float corner_radius)
      : fill_color_(fill_color),
        border_color_(border_color),
        corner_radius_(corner_radius) {}
  RoundedSurfaceBackground(const RoundedSurfaceBackground&) = delete;
  RoundedSurfaceBackground& operator=(const RoundedSurfaceBackground&) = delete;

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    DrawRoundedSurface(canvas, gfx::RectF(view->GetLocalBounds()),
                       corner_radius_, fill_color_, border_color_);
  }

  std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
    return gfx::RoundedCornersF(corner_radius_);
  }

 private:
  const SkColor fill_color_;
  const SkColor border_color_;
  const float corner_radius_;
};

class ActiveRowBackground final : public views::Background {
 public:
  ActiveRowBackground(float corner_radius, gfx::Insets insets)
      : corner_radius_(corner_radius), insets_(insets) {}
  ActiveRowBackground(const ActiveRowBackground&) = delete;
  ActiveRowBackground& operator=(const ActiveRowBackground&) = delete;

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    gfx::RectF bounds(view->GetLocalBounds());
    bounds.Inset(gfx::InsetsF(insets_));
    PaintSidebarRowSurface(canvas, view, bounds, corner_radius_,
                           visual_style::kSelectedSurface,
                           /*active_workspace_pill=*/true,
                           /*split_segment=*/false);
  }

  void OnViewThemeChanged(views::View* view) override { view->SchedulePaint(); }

  std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
    return gfx::RoundedCornersF(corner_radius_);
  }

 private:
  const float corner_radius_;
  const gfx::Insets insets_;
};

class ActiveFavoriteBackground final : public views::Background {
 public:
  explicit ActiveFavoriteBackground(float corner_radius)
      : corner_radius_(corner_radius) {}
  ActiveFavoriteBackground(const ActiveFavoriteBackground&) = delete;
  ActiveFavoriteBackground& operator=(const ActiveFavoriteBackground&) = delete;

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* const provider = view->GetColorProvider();
    if (!provider) {
      return;
    }
    const std::optional<SidebarWorkspaceAccentTokens> tokens =
        ResolveSidebarWorkspaceAccentForView(view);
    const SkColor fill = tokens.has_value()
                             ? tokens->active_pill_fill
                             : provider->GetColor(visual_style::kSelectedSurface);
    const SkColor border = tokens.has_value()
                               ? tokens->active_favorite_border
                               : provider->GetColor(visual_style::kAccent);
    DrawRoundedSurface(canvas, gfx::RectF(view->GetLocalBounds()),
                       corner_radius_, fill, border);
  }

  void OnViewThemeChanged(views::View* view) override { view->SchedulePaint(); }

  std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
    return gfx::RoundedCornersF(corner_radius_);
  }

 private:
  const float corner_radius_;
};

}  // namespace

SidebarWorkspaceAccentTokens ResolveSidebarWorkspaceAccent(
    SkColor accent,
    SkColor surface_background,
    SkColor selected_surface,
    SkColor primary_text,
    SkColor muted_text,
    bool high_contrast) {
  const SkColor opaque_accent = SkColorSetA(accent, SK_AlphaOPAQUE);
  const SkColor opaque_surface =
      SkColorSetA(surface_background, SK_AlphaOPAQUE);
  const SkColor opaque_selected = SkColorSetA(selected_surface, SK_AlphaOPAQUE);
  const SkColor opaque_text = SkColorSetA(primary_text, SK_AlphaOPAQUE);
  const SkColor opaque_muted = SkColorSetA(muted_text, SK_AlphaOPAQUE);
  const bool dark_surface = color_utils::IsDark(opaque_surface);
  const SkColor adapted =
      visual_style::AdaptDefaultAccent(opaque_accent, dark_surface);
  const SkColor ring =
      ResolveLuminousAccent(opaque_accent, adapted, opaque_surface,
                            dark_surface);

  SidebarWorkspaceAccentTokens tokens;
  tokens.badge_fill = adapted;
  tokens.badge_foreground = ResolveBadgeForeground(adapted);
  tokens.dot_active = ring;

  if (high_contrast) {
    tokens.active_pill_fill = opaque_selected;
    tokens.active_favorite_border = ring;
    tokens.divider_tint = opaque_text;
    tokens.dot_inactive = opaque_muted;
    return tokens;
  }

  tokens.active_pill_fill = ResolveActivePillFill(
      adapted, opaque_selected, opaque_text, opaque_muted, dark_surface);
  tokens.active_favorite_border =
      SkColorSetA(ring, dark_surface ? 0x9E : 0x8C);
  if (dark_surface) {
    tokens.selector_fill = SkColorSetA(ring, 0x29);
    tokens.selector_hover_fill = SkColorSetA(ring, 0x3D);
    tokens.selector_border = SkColorSetA(ring, 0x52);
  } else {
    const SkColor light_tint =
        color_utils::AlphaBlend(ring, SK_ColorWHITE, SkAlpha{0x10});
    tokens.selector_fill = SkColorSetA(light_tint, 0xA6);
    tokens.selector_hover_fill = SkColorSetA(light_tint, 0xCC);
    tokens.selector_border = SkColorSetA(ring, 0x47);
  }
  tokens.divider_tint =
      color_utils::AlphaBlend(ring, opaque_text, SkAlpha{0x8C});
  tokens.dot_inactive = color_utils::AlphaBlend(
      ring, opaque_muted, static_cast<SkAlpha>(dark_surface ? 0x78 : 0x70));
  return tokens;
}

std::optional<SidebarWorkspaceWash> ResolveSidebarWorkspaceWash(
    SkColor accent,
    SkColor surface_background,
    SkColor primary_text,
    SkColor muted_text,
    bool high_contrast,
    bool reduce_transparency,
    std::optional<SkColor> active_page_tint) {
  if (high_contrast) {
    return std::nullopt;
  }
  const SkColor opaque_accent = SkColorSetA(accent, SK_AlphaOPAQUE);
  const SkColor base_bg = SkColorSetA(surface_background, SK_AlphaOPAQUE);
  const bool dark_surface = color_utils::IsDark(base_bg);
  const SkColor adapted =
      visual_style::AdaptDefaultAccent(opaque_accent, dark_surface);
  const themes::OkLab lab = themes::SkColorToOkLab(adapted);
  const SkColor wash_source = themes::OkLabToSkColor(themes::LimitOkLabChroma(
      {dark_surface ? 0.44f : 0.76f, lab.a, lab.b},
      dark_surface ? 0.13f : 0.12f));

  // Smoothly interpolate Top-Aura strength by the active page tint's opacity
  // (up to the 8% / 0x14 sidebar_page_tint cap; opaque reduced-transparency
  // tints map to 1.0) so SidebarTintTransition fades never jump at alpha=0/1.
  constexpr float kReferencePageTintAlpha = 20.0f;
  const uint8_t page_tint_alpha =
      active_page_tint.has_value()
          ? static_cast<uint8_t>(SkColorGetA(*active_page_tint))
          : 0u;
  const float page_tint_weight =
      std::clamp(static_cast<float>(page_tint_alpha) / kReferencePageTintAlpha,
                 0.0f, 1.0f);
  const SkColor effective_bg =
      page_tint_alpha > 0u
          ? color_utils::AlphaBlend(
                SkColorSetA(*active_page_tint, SK_AlphaOPAQUE), base_bg,
                page_tint_alpha)
          : base_bg;

  const float standalone_top_alpha = dark_surface ? 0x52 : 0x47;
  const float tinted_top_alpha = dark_surface ? 0x3A : 0x30;
  const int max_top_alpha = static_cast<int>(std::lround(
      standalone_top_alpha +
      (tinted_top_alpha - standalone_top_alpha) * page_tint_weight));
  constexpr int kMinTopAlpha = 0x08;
  constexpr int kAlphaStep = 0x04;

  std::optional<uint8_t> safe_top_alpha;
  for (int alpha = max_top_alpha; alpha >= kMinTopAlpha; alpha -= kAlphaStep) {
    const SkColor on_base = color_utils::AlphaBlend(
        wash_source, base_bg, static_cast<SkAlpha>(alpha));
    const SkColor on_effective = color_utils::AlphaBlend(
        wash_source, effective_bg, static_cast<SkAlpha>(alpha));
    if (MeetsTextContrast(on_base, primary_text, muted_text) &&
        MeetsTextContrast(on_effective, primary_text, muted_text)) {
      safe_top_alpha = static_cast<uint8_t>(alpha);
      break;
    }
  }
  if (!safe_top_alpha.has_value()) {
    return std::nullopt;
  }

  const float mid_ratio = 0.40f + (0.30f - 0.40f) * page_tint_weight;
  const float bottom_ratio = 0.14f * (1.0f - page_tint_weight);
  const uint8_t top_alpha = *safe_top_alpha;
  const uint8_t mid_alpha = static_cast<uint8_t>(
      std::lround(static_cast<float>(top_alpha) * mid_ratio));
  const uint8_t bottom_alpha = static_cast<uint8_t>(
      std::lround(static_cast<float>(top_alpha) * bottom_ratio));

  SidebarWorkspaceWash wash;
  wash.middle_position = 0.42f + (0.44f - 0.42f) * page_tint_weight;
  if (reduce_transparency) {
    wash.top = color_utils::AlphaBlend(wash_source, effective_bg, top_alpha);
    wash.middle = color_utils::AlphaBlend(wash_source, effective_bg, mid_alpha);
    wash.bottom =
        color_utils::AlphaBlend(wash_source, effective_bg, bottom_alpha);
  } else {
    wash.top = SkColorSetA(wash_source, top_alpha);
    wash.middle = SkColorSetA(wash_source, mid_alpha);
    wash.bottom = SkColorSetA(wash_source, bottom_alpha);
  }
  return wash;
}

void PaintSidebarWorkspaceWash(gfx::Canvas* canvas,
                               const gfx::RectF& bounds,
                               float corner_radius,
                               const SidebarWorkspaceWash& wash) {
  if (bounds.IsEmpty()) {
    return;
  }
  gfx::ScopedCanvas scoped(canvas);
  if (corner_radius > 0.0f) {
    canvas->ClipPath(
        SkPath::RRect(gfx::RectFToSkRect(bounds), corner_radius, corner_radius),
        /*do_anti_alias=*/true);
  }
  const SkPoint points[2] = {SkPoint::Make(bounds.x(), bounds.y()),
                             SkPoint::Make(bounds.x(), bounds.bottom())};
  const SkColor4f colors[3] = {SkColor4f::FromColor(wash.top),
                               SkColor4f::FromColor(wash.middle),
                               SkColor4f::FromColor(wash.bottom)};
  const SkScalar positions[3] = {0.0f, wash.middle_position, 1.0f};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors, positions, 3, SkTileMode::kClamp));
  canvas->sk_canvas()->drawRect(gfx::RectFToSkRect(bounds), flags);
}

void SetSidebarWorkspaceAccentForView(views::View* root,
                                      std::optional<SkColor> accent,
                                      bool high_contrast) {
  if (!root) {
    return;
  }
  const int encoded =
      accent.has_value() ? static_cast<int>(*accent & 0x00FFFFFFu) : -1;
  const int hc = high_contrast ? 1 : 0;
  if (root->GetProperty(kWorkspaceAccentRgbKey) == encoded &&
      root->GetProperty(kWorkspaceHighContrastKey) == hc) {
    return;
  }
  root->SetProperty(kWorkspaceAccentRgbKey, encoded);
  root->SetProperty(kWorkspaceHighContrastKey, hc);
  SchedulePaintSubtree(root);
}

std::optional<SkColor> GetSidebarWorkspaceAccentForView(
    const views::View* view) {
  for (; view; view = view->parent()) {
    const int encoded = view->GetProperty(kWorkspaceAccentRgbKey);
    if (encoded >= 0) {
      return SkColorSetA(static_cast<SkColor>(encoded), SK_AlphaOPAQUE);
    }
  }
  return std::nullopt;
}

bool GetSidebarHighContrastForView(const views::View* view) {
  for (; view; view = view->parent()) {
    const int hc = view->GetProperty(kWorkspaceHighContrastKey);
    if (hc >= 0) {
      return hc != 0;
    }
  }
  return false;
}

std::optional<SidebarWorkspaceAccentTokens>
ResolveSidebarWorkspaceAccentForView(const views::View* view) {
  if (!view || !view->GetColorProvider()) {
    return std::nullopt;
  }
  const std::optional<SkColor> accent = GetSidebarWorkspaceAccentForView(view);
  if (!accent.has_value()) {
    return std::nullopt;
  }
  const ui::ColorProvider* const colors = view->GetColorProvider();
  return ResolveSidebarWorkspaceAccent(
      *accent, colors->GetColor(visual_style::kChromeSurface),
      colors->GetColor(visual_style::kSelectedSurface),
      colors->GetColor(visual_style::kText),
      colors->GetColor(visual_style::kMutedText),
      GetSidebarHighContrastForView(view));
}

void PaintSidebarRowSurface(gfx::Canvas* canvas,
                            const views::View* view,
                            const gfx::RectF& bounds,
                            float corner_radius,
                            ui::ColorId fallback_surface_color,
                            bool active_workspace_pill,
                            bool split_segment) {
  if (!view || !view->GetColorProvider() || bounds.IsEmpty()) {
    return;
  }
  const ui::ColorProvider* const colors = view->GetColorProvider();
  const std::optional<SidebarWorkspaceAccentTokens> tokens =
      active_workspace_pill ? ResolveSidebarWorkspaceAccentForView(view)
                            : std::nullopt;
  const SkColor fill_color = tokens.has_value()
                                 ? tokens->active_pill_fill
                                 : colors->GetColor(fallback_surface_color);
  if (split_segment) {
    cc::PaintFlags fill;
    fill.setAntiAlias(false);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(fill_color);
    canvas->DrawRect(bounds, fill);
    return;
  }
  const SkColor border_color =
      tokens.has_value() ? tokens->active_pill_border : SK_ColorTRANSPARENT;
  DrawRoundedSurface(canvas, bounds, corner_radius, fill_color, border_color);
}

std::unique_ptr<views::Background> CreateSidebarRoundedSurfaceBackground(
    SkColor fill_color,
    SkColor border_color,
    float corner_radius) {
  return std::make_unique<RoundedSurfaceBackground>(fill_color, border_color,
                                                    corner_radius);
}

std::unique_ptr<views::Background> CreateSidebarActiveRowBackground(
    float corner_radius,
    gfx::Insets insets) {
  return std::make_unique<ActiveRowBackground>(corner_radius, insets);
}

std::unique_ptr<views::Background> CreateSidebarActiveFavoriteBackground(
    float corner_radius) {
  return std::make_unique<ActiveFavoriteBackground>(corner_radius);
}

}  // namespace ahoi::appearance
