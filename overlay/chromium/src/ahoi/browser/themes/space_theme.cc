// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme.h"

#include <algorithm>
#include <utility>

namespace ahoi::themes {

SpaceTheme::SpaceTheme() = default;
SpaceTheme::SpaceTheme(std::vector<SkColor> theme_stops,
                       int theme_grain_percent)
    : stops(std::move(theme_stops)), grain_percent(theme_grain_percent) {}
SpaceTheme::SpaceTheme(const SpaceTheme&) = default;
SpaceTheme& SpaceTheme::operator=(const SpaceTheme&) = default;
SpaceTheme::SpaceTheme(SpaceTheme&&) = default;
SpaceTheme& SpaceTheme::operator=(SpaceTheme&&) = default;
SpaceTheme::~SpaceTheme() = default;

std::optional<SpaceTheme> NormalizeSpaceTheme(SpaceTheme theme) {
  if (theme.stops.empty()) {
    return std::nullopt;
  }
  if (theme.stops.size() > kMaxSpaceThemeStops) {
    theme.stops.resize(kMaxSpaceThemeStops);
  }
  for (SkColor& stop : theme.stops) {
    stop = SkColorSetA(stop, SK_AlphaOPAQUE);
  }
  theme.grain_percent =
      std::clamp(theme.grain_percent, 0, kMaxSpaceThemeGrainPercent);
  return theme;
}

SpaceTheme SpaceThemeFromAccent(SkColor accent) {
  return SpaceTheme({SkColorSetA(accent, SK_AlphaOPAQUE)}, 0);
}

std::optional<uint32_t> EffectiveAccentArgb(
    const std::optional<SpaceTheme>& theme,
    std::optional<uint32_t> legacy_accent_argb) {
  if (theme.has_value() && !theme->stops.empty()) {
    return static_cast<uint32_t>(SkColorSetA(theme->accent(), SK_AlphaOPAQUE));
  }
  return legacy_accent_argb;
}

std::optional<SpaceTheme> ReconcileSpaceTheme(
    std::optional<SpaceTheme> theme,
    std::optional<uint32_t> accent_argb) {
  if (!theme.has_value() || !accent_argb.has_value()) {
    return std::nullopt;
  }
  std::optional<SpaceTheme> normalized = NormalizeSpaceTheme(std::move(*theme));
  if (!normalized.has_value()) {
    return std::nullopt;
  }
  normalized->stops.front() =
      SkColorSetA(static_cast<SkColor>(*accent_argb), SK_AlphaOPAQUE);
  return normalized;
}

std::optional<SpaceTheme> StoredSpaceTheme(
    std::optional<SpaceTheme> theme,
    std::optional<uint32_t> accent_argb) {
  std::optional<SpaceTheme> reconciled =
      ReconcileSpaceTheme(std::move(theme), accent_argb);
  if (!reconciled.has_value() ||
      (!reconciled->IsGradient() && reconciled->grain_percent == 0)) {
    return std::nullopt;
  }
  return reconciled;
}

}  // namespace ahoi::themes
