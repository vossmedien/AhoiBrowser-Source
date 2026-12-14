// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPACE_THEME_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPACE_THEME_H_

#include <optional>

#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/themes/space_theme_resolver.h"
#include "ahoi/browser/ui/appearance/space_theme_transition.h"
#include "base/memory/raw_ptr.h"

namespace gfx {
class Canvas;
class RectF;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace ahoi::sidebar {

// The active Space's gradient on one window's sidebar surface (V8, #39). It
// resolves the Workspace theme against the sidebar's own colours, crossfades
// between Spaces through SpaceThemeTransition and repaints `host`, which
// paints it over its surface background in OnPaint.
class SidebarSpaceTheme final
    : public appearance::SpaceThemeTransition::Observer {
 public:
  explicit SidebarSpaceTheme(views::View* host);
  SidebarSpaceTheme(const SidebarSpaceTheme&) = delete;
  SidebarSpaceTheme& operator=(const SidebarSpaceTheme&) = delete;
  ~SidebarSpaceTheme() override;

  // Shows `theme` resolved for `surface`. One colour, high contrast or a
  // gradient that cannot be made legible show the plain surface. `animate`
  // crossfades (a Space switch or an edit); an appearance change snaps.
  void Show(const std::optional<themes::SpaceTheme>& theme,
            const themes::SpaceThemeSurface& surface,
            bool high_contrast,
            bool animate);

  // A gradient is the target: other sidebar tints stand back for it.
  bool HasGradient() const { return transition_.target().has_value(); }

  void Paint(gfx::Canvas* canvas,
             const gfx::RectF& bounds,
             float corner_radius) const;

  appearance::SpaceThemeTransition& transition_for_testing() {
    return transition_;
  }

 private:
  // appearance::SpaceThemeTransition::Observer:
  void OnSpaceThemeTransitionUpdated() override;

  const raw_ptr<views::View> host_;
  appearance::SpaceThemeTransition transition_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPACE_THEME_H_
