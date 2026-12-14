// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_THEMES_SPACE_THEME_RESOLVER_H_
#define AHOI_BROWSER_THEMES_SPACE_THEME_RESOLVER_H_

#include <optional>
#include <vector>

#include "ahoi/browser/themes/space_theme.h"
#include "third_party/skia/include/core/SkColor.h"

namespace ahoi::themes {

// Row text on a themed sidebar must keep normal text contrast (WCAG AA).
inline constexpr float kSpaceThemeMinTextContrast = 4.5f;
// Dense stops per gradient segment. Every platform paints these stops with
// plain sRGB interpolation, which stays close to the true OKLab blend (a few
// 8-bit steps at most between strongly different hues) and needs no OKLab
// support in the graphics stack. The contrast check covers the sRGB colours
// between the stops, so legibility holds for exactly what is painted.
inline constexpr int kSpaceThemeSamplesPerSegment = 8;
// Grain at 100 % paints at this opacity.
inline constexpr float kSpaceThemeMaxGrainOpacity = 0.08f;

// The resolved colours of the sidebar surface that a theme is painted on.
struct SpaceThemeSurface {
  // Opaque sidebar background of the active appearance.
  SkColor background = SK_ColorWHITE;
  // Row title and secondary row text colours of the active appearance.
  SkColor primary_text = SK_ColorBLACK;
  SkColor secondary_text = SK_ColorBLACK;
};

// A theme turned into paintable colours for one appearance.
struct ResolvedSpaceTheme {
  ResolvedSpaceTheme();
  ResolvedSpaceTheme(const ResolvedSpaceTheme&);
  ResolvedSpaceTheme& operator=(const ResolvedSpaceTheme&);
  ResolvedSpaceTheme(ResolvedSpaceTheme&&);
  ResolvedSpaceTheme& operator=(ResolvedSpaceTheme&&);
  ~ResolvedSpaceTheme();

  bool operator==(const ResolvedSpaceTheme&) const = default;

  // Opaque sRGB colours from top to bottom, at least two.
  std::vector<SkColor> colors;
  // Positions in [0, 1], ascending, one per colour; first 0 and last 1.
  std::vector<float> positions;
  // Opacity of the grain overlay, 0 when grain is off.
  float grain_opacity = 0.0f;
};

// Resolves `theme` for the sidebar `surface`.
//
// Legibility wins over colour fidelity: each stop keeps its hue but moves to
// a calm lightness band next to the surface (lighter for dark text, darker
// for light text) with limited chroma. The OKLab blend between the stops is
// sampled densely and every sample, with its worst grain speck, must give
// both text colours at least kSpaceThemeMinTextContrast; otherwise the stops
// move further towards the safe side until they do.
//
// Returns std::nullopt, meaning "paint the plain surface", for a theme with a
// single colour (that is today's accent and tints nothing), under
// high-contrast mode, and when no tone of the theme can satisfy the contrast
// floor on this surface.
std::optional<ResolvedSpaceTheme> ResolveSpaceTheme(
    const SpaceTheme& theme,
    const SpaceThemeSurface& surface,
    bool high_contrast);

// The lowest contrast of either text colour against `resolved` as painted:
// every stop and the sRGB colours between neighbouring stops, each with the
// darkest or lightest grain speck painted over it, so neither interpolation
// nor grain lowers row contrast below the checked value.
float MinimumTextContrast(const ResolvedSpaceTheme& resolved,
                          const SpaceThemeSurface& surface);

}  // namespace ahoi::themes

#endif  // AHOI_BROWSER_THEMES_SPACE_THEME_RESOLVER_H_
