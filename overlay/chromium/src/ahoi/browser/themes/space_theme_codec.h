// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_THEMES_SPACE_THEME_CODEC_H_
#define AHOI_BROWSER_THEMES_SPACE_THEME_CODEC_H_

#include <optional>

#include "ahoi/browser/themes/space_theme.h"
#include "base/values.h"

namespace ahoi::themes {

// Stored and synced form of a Space theme, the optional Workspace field
// "theme" (schema version 1):
//
//   {"v": 1, "stops": [<ARGB as int32>, ...], "grain": <0..100>}
//
// ARGB values use the same signed 32-bit integer encoding as the existing
// `accent_argb` field. `stops[0]` always equals `accent_argb`; a client that
// does not know "theme" ignores it and keeps showing that accent.
//
// Writing normalizes first (opaque stops, at most kMaxSpaceThemeStops, grain
// clamped); a theme without stops writes nothing, so callers omit the field.
//
// Reading is tolerant towards newer writers: unknown keys are ignored, more
// than kMaxSpaceThemeStops stops keep the first ones, and a higher "v" is
// read with the fields this version knows. Integers may arrive as integral
// doubles, as for `accent_argb`. A malformed theme (missing or non-integer
// stops, invalid version) reads as std::nullopt, so the Space falls back to
// its accent instead of rendering a partial theme. Callers pass the result
// through ReconcileSpaceTheme() together with the record's `accent_argb`.
inline constexpr char kSpaceThemeKey[] = "theme";
inline constexpr char kSpaceThemeVersionKey[] = "v";
inline constexpr char kSpaceThemeStopsKey[] = "stops";
inline constexpr char kSpaceThemeGrainKey[] = "grain";
inline constexpr int kSpaceThemeSchemaVersion = 1;

std::optional<base::DictValue> SpaceThemeToValue(const SpaceTheme& theme);
std::optional<SpaceTheme> SpaceThemeFromValue(const base::DictValue& value);

}  // namespace ahoi::themes

#endif  // AHOI_BROWSER_THEMES_SPACE_THEME_CODEC_H_
