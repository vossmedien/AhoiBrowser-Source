// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/arc_window_theme.h"

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/themes/oklab.h"
#include "base/numerics/safe_conversions.h"

namespace ahoi::themes {

namespace {

// Swift enums with associated values are stored as {"<case>": {"_0": ...}}.
const base::DictValue* Payload(const base::DictValue* dict,
                               std::string_view case_name) {
  if (!dict) {
    return nullptr;
  }
  const base::DictValue* wrapper = dict->FindDict(case_name);
  return wrapper ? wrapper->FindDict("_0") : nullptr;
}

// sRGB transfer, mirrored for the negative values of extended sRGB.
float ToLinear(double encoded) {
  const float c = static_cast<float>(encoded);
  const float magnitude = std::fabs(c);
  const float linear = magnitude <= 0.04045f
                           ? magnitude / 12.92f
                           : std::pow((magnitude + 0.055f) / 1.055f, 2.4f);
  return std::copysign(linear, c);
}

std::optional<SkColor> ArcColor(const base::DictValue* color) {
  if (!color) {
    return std::nullopt;
  }
  const std::optional<double> red = color->FindDouble("red");
  const std::optional<double> green = color->FindDouble("green");
  const std::optional<double> blue = color->FindDouble("blue");
  if (!red || !green || !blue || !std::isfinite(*red) ||
      !std::isfinite(*green) || !std::isfinite(*blue)) {
    return std::nullopt;
  }
  float r = ToLinear(*red);
  float g = ToLinear(*green);
  float b = ToLinear(*blue);
  const std::string* space = color->FindString("colorSpace");
  if (space && *space == "displayP3") {
    // Linear Display P3 to linear sRGB (both D65).
    const float sr = 1.2249401f * r - 0.2249404f * g;
    const float sg = -0.0420569f * r + 1.0420571f * g;
    const float sb = -0.0196376f * r - 0.0786361f * g + 1.0982735f * b;
    r = sr;
    g = sg;
    b = sb;
  }
  return OkLabToSkColor(LinearSrgbToOkLab(r, g, b));
}

// Accepts a bare colour or a {"color": ...} wrapper.
std::optional<SkColor> ArcListColor(const base::Value& entry) {
  const base::DictValue* dict = entry.GetIfDict();
  if (!dict) {
    return std::nullopt;
  }
  if (const base::DictValue* wrapped = dict->FindDict("color")) {
    return ArcColor(wrapped);
  }
  return ArcColor(dict);
}

int GrainPercent(const base::DictValue* fill) {
  const base::DictValue* modifiers =
      fill ? fill->FindDict("modifiers") : nullptr;
  if (!modifiers) {
    return 0;
  }
  const std::string* overlay = modifiers->FindString("overlay");
  const std::optional<double> noise = modifiers->FindDouble("noiseFactor");
  if (!overlay || *overlay != "grain" || !noise || !std::isfinite(*noise)) {
    return 0;
  }
  return base::ClampRound<int>(*noise * kMaxSpaceThemeGrainPercent);
}

}  // namespace

std::optional<SpaceTheme> SpaceThemeFromArcWindowTheme(
    const base::DictValue& window_theme) {
  const base::DictValue* background = window_theme.FindDict("background");
  const base::DictValue* single = Payload(background, "single");
  const base::DictValue* style = single ? single->FindDict("style") : nullptr;
  const base::DictValue* color_style = Payload(style, "color");

  std::vector<SkColor> stops;
  int grain_percent = 0;
  if (const base::DictValue* gradient =
          Payload(color_style, "blendedGradient")) {
    if (const base::ListValue* base_colors = gradient->FindList("baseColors")) {
      for (const base::Value& entry : *base_colors) {
        if (std::optional<SkColor> color = ArcListColor(entry)) {
          stops.push_back(*color);
        }
      }
    }
    grain_percent = GrainPercent(gradient);
  } else if (const base::DictValue* fill =
                 Payload(color_style, "blendedSingleColor")) {
    if (std::optional<SkColor> color = ArcColor(fill->FindDict("color"))) {
      stops.push_back(*color);
    }
    grain_percent = GrainPercent(fill);
  }

  if (stops.empty()) {
    const base::DictValue* palette =
        window_theme.FindDict("primaryColorPalette");
    if (std::optional<SkColor> mid_tone =
            ArcColor(palette ? palette->FindDict("midTone") : nullptr)) {
      stops.push_back(*mid_tone);
    }
  }
  return NormalizeSpaceTheme(SpaceTheme(std::move(stops), grain_percent));
}

}  // namespace ahoi::themes
