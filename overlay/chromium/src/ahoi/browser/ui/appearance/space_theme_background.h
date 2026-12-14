// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_BACKGROUND_H_
#define AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_BACKGROUND_H_

#include "ahoi/browser/themes/space_theme_resolver.h"
#include "base/memory/raw_ptr.h"
#include "ui/views/background.h"

namespace gfx {
class Canvas;
class ImageSkia;
class RectF;
}  // namespace gfx

namespace ahoi::appearance {

class SpaceThemeTransition;

// Edge length of the grain tile in DIP.
inline constexpr int kSpaceThemeGrainTileSize = 64;

// Deterministic grain tile: black and white specks with varying alpha, the
// same on every launch and device so screenshots stay comparable.
const gfx::ImageSkia& GetSpaceThemeGrainTile();

// Paints `theme` top to bottom into `bounds`, clipped to `corner_radius`,
// with `alpha` (0 to 1) for crossfades, then its grain if any.
void PaintSpaceTheme(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float corner_radius,
                     const themes::ResolvedSpaceTheme& theme,
                     float alpha);

// Sidebar background for a themed Space. It paints the layers of a
// SpaceThemeTransition over whatever the view painted before (the plain
// sidebar surface, glass or opaque), so a Space without a gradient keeps the
// existing look unchanged. The transition must outlive this background.
class SpaceThemeBackground : public views::Background {
 public:
  SpaceThemeBackground(const SpaceThemeTransition* transition,
                       float corner_radius);
  SpaceThemeBackground(const SpaceThemeBackground&) = delete;
  SpaceThemeBackground& operator=(const SpaceThemeBackground&) = delete;
  ~SpaceThemeBackground() override;

  // views::Background:
  void Paint(gfx::Canvas* canvas, views::View* view) const override;

 private:
  const raw_ptr<const SpaceThemeTransition> transition_;
  const float corner_radius_;
};

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_BACKGROUND_H_
