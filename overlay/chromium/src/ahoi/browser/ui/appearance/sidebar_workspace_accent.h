// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_WORKSPACE_ACCENT_H_
#define AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_WORKSPACE_ACCENT_H_

#include <memory>
#include <optional>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"

namespace gfx {
class Canvas;
class RectF;
}  // namespace gfx

namespace views {
class Background;
class View;
}  // namespace views

namespace ahoi::appearance {

// Resolved colours for the active Workspace's colour presence across one
// sidebar. Computed in OKLab so every Workspace hue reads clearly while
// preserving WCAG AA (>= 4.5:1) contrast for primary and secondary text
// in both Dark and Light modes.
struct SidebarWorkspaceAccentTokens {
  // Solid Workspace badge fill and its contrast-guaranteed (>= 4.5:1) glyph.
  SkColor badge_fill = SK_ColorTRANSPARENT;
  SkColor badge_foreground = SK_ColorTRANSPARENT;

  // Workspace selector pill fills and subtle 1px full-perimeter hairline.
  // Transparent under high contrast so the host keeps standard resting chrome.
  SkColor selector_fill = SK_ColorTRANSPARENT;
  SkColor selector_hover_fill = SK_ColorTRANSPARENT;
  SkColor selector_border = SK_ColorTRANSPARENT;

  // Active tab pill (saved and open rows) and active favourite tile.
  SkColor active_pill_fill = SK_ColorTRANSPARENT;
  SkColor active_pill_border = SK_ColorTRANSPARENT;
  SkColor active_favorite_border = SK_ColorTRANSPARENT;

  // Pre-alpha colour for the feathered section divider hairline, plus dot
  // colours for the bottom Workspace switcher strip.
  SkColor divider_tint = SK_ColorTRANSPARENT;
  SkColor dot_active = SK_ColorTRANSPARENT;
  SkColor dot_inactive = SK_ColorTRANSPARENT;
};

// Soft vertical Top-Aura painted behind the sidebar for single-colour
// Workspaces when no multi-stop Space gradient is active.
struct SidebarWorkspaceWash {
  SkColor top = SK_ColorTRANSPARENT;
  SkColor middle = SK_ColorTRANSPARENT;
  SkColor bottom = SK_ColorTRANSPARENT;
  float middle_position = 0.42f;
};

// Resolves all Workspace colour tokens against one sidebar surface's palette.
SidebarWorkspaceAccentTokens ResolveSidebarWorkspaceAccent(
    SkColor accent,
    SkColor surface_background,
    SkColor selected_surface,
    SkColor primary_text,
    SkColor muted_text,
    bool high_contrast = false);

// Resolves the contrast-checked Top-Aura wash. Returns std::nullopt under high
// contrast or if the surface cannot maintain >= 4.5:1 text contrast.
// When `active_page_tint` is present, the wash tapers off more quickly and
// checks combined worst-case contrast so both layers harmonize cleanly.
std::optional<SidebarWorkspaceWash> ResolveSidebarWorkspaceWash(
    SkColor accent,
    SkColor surface_background,
    SkColor primary_text,
    SkColor muted_text,
    bool high_contrast,
    bool reduce_transparency,
    std::optional<SkColor> active_page_tint = std::nullopt);

// Paints a resolved Top-Aura wash clipped to `corner_radius`.
void PaintSidebarWorkspaceWash(gfx::Canvas* canvas,
                               const gfx::RectF& bounds,
                               float corner_radius,
                               const SidebarWorkspaceWash& wash);

// Projects the active Workspace accent through one sidebar's Views tree
// without process-global state, so multiple windows/profiles stay isolated.
void SetSidebarWorkspaceAccentForView(views::View* root,
                                      std::optional<SkColor> accent,
                                      bool high_contrast);
std::optional<SkColor> GetSidebarWorkspaceAccentForView(
    const views::View* view);
bool GetSidebarHighContrastForView(const views::View* view);
std::optional<SidebarWorkspaceAccentTokens>
ResolveSidebarWorkspaceAccentForView(const views::View* view);

// Paints a sidebar row's background surface, applying the active Workspace
// pill fill and subtle 1px hairline border when `active_workspace_pill` holds.
void PaintSidebarRowSurface(gfx::Canvas* canvas,
                            const views::View* view,
                            const gfx::RectF& bounds,
                            float corner_radius,
                            ui::ColorId fallback_surface_color,
                            bool active_workspace_pill,
                            bool split_segment);

// Paint-time views::Background helpers that stay in sync with theme flips and
// live Workspace colour edits without rebuilding controls.
std::unique_ptr<views::Background> CreateSidebarRoundedSurfaceBackground(
    SkColor fill_color,
    SkColor border_color,
    float corner_radius);
std::unique_ptr<views::Background> CreateSidebarActiveRowBackground(
    float corner_radius,
    gfx::Insets insets);
std::unique_ptr<views::Background> CreateSidebarActiveFavoriteBackground(
    float corner_radius);

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_WORKSPACE_ACCENT_H_
