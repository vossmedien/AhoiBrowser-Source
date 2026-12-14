// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_space_theme.h"

#include "ahoi/browser/ui/appearance/space_theme_background.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

SidebarSpaceTheme::SidebarSpaceTheme(views::View* host) : host_(host) {}

SidebarSpaceTheme::~SidebarSpaceTheme() = default;

void SidebarSpaceTheme::Show(const std::optional<themes::SpaceTheme>& theme,
                             const themes::SpaceThemeSurface& surface,
                             bool high_contrast,
                             bool animate) {
  transition_.SetTarget(
      theme.has_value()
          ? themes::ResolveSpaceTheme(*theme, surface, high_contrast)
          : std::nullopt,
      animate);
}

void SidebarSpaceTheme::Paint(gfx::Canvas* canvas,
                              const gfx::RectF& bounds,
                              float corner_radius) const {
  for (const appearance::SpaceThemeLayer& layer : transition_.layers()) {
    appearance::PaintSpaceTheme(canvas, bounds, corner_radius, *layer.theme,
                                layer.alpha);
  }
}

void SidebarSpaceTheme::OnSpaceThemeTransitionUpdated() {
  if (host_) {
    host_->SchedulePaint();
  }
}

}  // namespace ahoi::sidebar
