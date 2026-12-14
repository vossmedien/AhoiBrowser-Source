// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme_codec.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace ahoi::themes {

namespace {

// Same rule as the sync reader for `accent_argb`
// (sync/sync_serialization_internal.cc): an int, or an integral double in
// int32 range, because some writers carry JSON numbers as doubles.
std::optional<int> ReadInt32(const base::Value* value) {
  if (!value) {
    return std::nullopt;
  }
  if (value->is_int()) {
    return value->GetInt();
  }
  if (!value->is_double()) {
    return std::nullopt;
  }
  const double number = value->GetDouble();
  if (!std::isfinite(number) || std::trunc(number) != number ||
      number < std::numeric_limits<int>::min() ||
      number > std::numeric_limits<int>::max()) {
    return std::nullopt;
  }
  return static_cast<int>(number);
}

}  // namespace

std::optional<base::DictValue> SpaceThemeToValue(const SpaceTheme& theme) {
  const std::optional<SpaceTheme> normalized = NormalizeSpaceTheme(theme);
  if (!normalized.has_value()) {
    return std::nullopt;
  }
  base::ListValue stops;
  for (SkColor stop : normalized->stops) {
    stops.Append(static_cast<int>(static_cast<uint32_t>(stop)));
  }
  base::DictValue value;
  value.Set(kSpaceThemeVersionKey, kSpaceThemeSchemaVersion);
  value.Set(kSpaceThemeStopsKey, std::move(stops));
  value.Set(kSpaceThemeGrainKey, normalized->grain_percent);
  return value;
}

std::optional<SpaceTheme> SpaceThemeFromValue(const base::DictValue& value) {
  const std::optional<int> version =
      ReadInt32(value.Find(kSpaceThemeVersionKey));
  if (!version.has_value() || *version < kSpaceThemeSchemaVersion) {
    return std::nullopt;
  }
  const base::ListValue* stops = value.FindList(kSpaceThemeStopsKey);
  if (!stops || stops->empty()) {
    return std::nullopt;
  }
  std::vector<SkColor> colors;
  colors.reserve(kMaxSpaceThemeStops);
  for (const base::Value& stop : *stops) {
    const std::optional<int> argb = ReadInt32(&stop);
    if (!argb.has_value()) {
      return std::nullopt;
    }
    if (colors.size() < kMaxSpaceThemeStops) {
      colors.push_back(static_cast<SkColor>(static_cast<uint32_t>(*argb)));
    }
  }
  // Grain is decorative: an unreadable value means none.
  return NormalizeSpaceTheme(
      SpaceTheme(std::move(colors),
                 ReadInt32(value.Find(kSpaceThemeGrainKey)).value_or(0)));
}

}  // namespace ahoi::themes
