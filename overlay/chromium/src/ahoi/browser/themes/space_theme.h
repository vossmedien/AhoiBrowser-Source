// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_THEMES_SPACE_THEME_H_
#define AHOI_BROWSER_THEMES_SPACE_THEME_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "third_party/skia/include/core/SkColor.h"

namespace ahoi::themes {

inline constexpr size_t kMaxSpaceThemeStops = 3;
inline constexpr int kMaxSpaceThemeGrainPercent = 100;

// The user's theme of one Space (Workspace): one to three colours, painted as
// a top-to-bottom gradient behind the sidebar, plus optional grain.
//
// `stops[0]` is always the Space accent (dot, focus, selection). A theme with
// a single stop is exactly today's accent and paints no gradient, so a client
// that only knows the legacy `accent_argb` shows the same Space as one that
// knows the theme.
struct SpaceTheme {
  SpaceTheme();
  SpaceTheme(std::vector<SkColor> theme_stops, int theme_grain_percent);
  SpaceTheme(const SpaceTheme&);
  SpaceTheme& operator=(const SpaceTheme&);
  SpaceTheme(SpaceTheme&&);
  SpaceTheme& operator=(SpaceTheme&&);
  ~SpaceTheme();

  bool operator==(const SpaceTheme&) const = default;

  bool IsGradient() const { return stops.size() >= 2; }
  SkColor accent() const { return stops.front(); }

  // Opaque sRGB colours, top to bottom. Never empty in a normalized theme.
  std::vector<SkColor> stops;
  // 0 (off) to 100 (strongest). Decorative only, never affects contrast.
  int grain_percent = 0;
};

// Returns the theme with opaque stops, at most kMaxSpaceThemeStops of them,
// and the grain clamped to its range; std::nullopt when there is no stop.
std::optional<SpaceTheme> NormalizeSpaceTheme(SpaceTheme theme);

// The theme a Space has when only the legacy accent is known.
SpaceTheme SpaceThemeFromAccent(SkColor accent);

// The accent that older clients must see for a Space: the opaque first stop
// of a theme, otherwise the legacy accent. Writers store this value in
// `accent_argb` next to the theme so both fields always agree.
std::optional<uint32_t> EffectiveAccentArgb(
    const std::optional<SpaceTheme>& theme,
    std::optional<uint32_t> legacy_accent_argb);

// Reconciles a stored or received theme with the record's `accent_argb`.
// A client that does not know themes may change the accent and carry the
// theme along unchanged; its accent is then the newer user choice:
// - no theme: none;
// - no accent: the accent was cleared, so the theme goes too;
// - first stop differs from the accent: the accent replaces the first stop,
//   the other stops and the grain stay.
std::optional<SpaceTheme> ReconcileSpaceTheme(
    std::optional<SpaceTheme> theme,
    std::optional<uint32_t> accent_argb);

// The theme a Workspace row stores next to `accent_argb`, reconciled with it
// (ReconcileSpaceTheme). Only a gradient or grain needs a stored theme: a
// single colour without grain is the accent alone, so it yields none and the
// row stays byte-for-byte what an older client writes.
std::optional<SpaceTheme> StoredSpaceTheme(std::optional<SpaceTheme> theme,
                                           std::optional<uint32_t> accent_argb);

}  // namespace ahoi::themes

#endif  // AHOI_BROWSER_THEMES_SPACE_THEME_H_
