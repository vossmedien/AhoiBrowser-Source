// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_THEMES_ARC_WINDOW_THEME_H_
#define AHOI_BROWSER_THEMES_ARC_WINDOW_THEME_H_

#include <optional>

#include "ahoi/browser/themes/space_theme.h"
#include "base/values.h"

namespace ahoi::themes {

// Reads the theme of one Arc Space from `customInfo.windowTheme` in Arc's
// StorableSidebar.json.
//
// Arc keeps the background under
//   background.single._0.style.color._0.<kind>._0
// where <kind> is `blendedSingleColor` (one `color`) or `blendedGradient`
// (a `baseColors` list). Each colour is {red, green, blue, alpha, colorSpace}
// with components in [0, 1] that may exceed that range for `extendedSRGB`;
// `displayP3` colours are converted to sRGB. `modifiers.overlay == "grain"`
// with `modifiers.noiseFactor` in [0, 1] becomes the grain percentage.
// Without a background the palette's `primaryColorPalette.midTone` becomes a
// single-colour theme. Alpha, vibrancy and intensity have no Ahoi
// counterpart and are ignored.
//
// Returns std::nullopt when no usable colour is present; the caller then
// keeps whatever accent it derived otherwise.
std::optional<SpaceTheme> SpaceThemeFromArcWindowTheme(
    const base::DictValue& window_theme);

}  // namespace ahoi::themes

#endif  // AHOI_BROWSER_THEMES_ARC_WINDOW_THEME_H_
