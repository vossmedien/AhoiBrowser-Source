// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/oklab.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ahoi::themes {

namespace {

using Rgb = std::array<float, 3>;

// Tolerance for treating a linear component as inside [0, 1]. It is far below
// one 8-bit step, so accepted colours round to the same sRGB value.
constexpr float kGamutEpsilon = 1e-4f;
constexpr int kGamutSearchSteps = 24;

float SrgbToLinear(float c) {
  return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float LinearToSrgb(float c) {
  return c <= 0.0031308f ? c * 12.92f
                         : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

Rgb OkLabToLinearSrgb(const OkLab& c) {
  const float l_ = c.l + 0.3963377774f * c.a + 0.2158037573f * c.b;
  const float m_ = c.l - 0.1055613458f * c.a - 0.0638541728f * c.b;
  const float s_ = c.l - 0.0894841775f * c.a - 1.2914855480f * c.b;
  const float l = l_ * l_ * l_;
  const float m = m_ * m_ * m_;
  const float s = s_ * s_ * s_;
  return {4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
          -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
          -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s};
}

bool InGamut(const Rgb& rgb) {
  return std::all_of(rgb.begin(), rgb.end(), [](float v) {
    return v >= -kGamutEpsilon && v <= 1.0f + kGamutEpsilon;
  });
}

U8CPU ToChannel(float linear) {
  const float encoded = LinearToSrgb(std::clamp(linear, 0.0f, 1.0f));
  return static_cast<U8CPU>(std::lround(encoded * 255.0f));
}

}  // namespace

OkLab LinearSrgbToOkLab(float r, float g, float b) {
  const float l =
      std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
  const float m =
      std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
  const float s =
      std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
  return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
          1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
          0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

OkLab SkColorToOkLab(SkColor color) {
  return LinearSrgbToOkLab(SrgbToLinear(SkColorGetR(color) / 255.0f),
                           SrgbToLinear(SkColorGetG(color) / 255.0f),
                           SrgbToLinear(SkColorGetB(color) / 255.0f));
}

SkColor OkLabToSkColor(const OkLab& color) {
  OkLab target = color;
  target.l = std::clamp(target.l, 0.0f, 1.0f);
  Rgb rgb = OkLabToLinearSrgb(target);
  if (!InGamut(rgb)) {
    // Bisect the chroma scale: 0 is always in gamut for a clamped lightness.
    float inside = 0.0f;
    float outside = 1.0f;
    for (int i = 0; i < kGamutSearchSteps; ++i) {
      const float k = (inside + outside) / 2.0f;
      if (InGamut(OkLabToLinearSrgb({target.l, target.a * k, target.b * k}))) {
        inside = k;
      } else {
        outside = k;
      }
    }
    rgb = OkLabToLinearSrgb({target.l, target.a * inside, target.b * inside});
  }
  return SkColorSetRGB(ToChannel(rgb[0]), ToChannel(rgb[1]), ToChannel(rgb[2]));
}

float OkLabChroma(const OkLab& color) {
  return std::hypot(color.a, color.b);
}

OkLab LimitOkLabChroma(const OkLab& color, float max_chroma) {
  const float chroma = OkLabChroma(color);
  if (chroma <= max_chroma || chroma <= 0.0f) {
    return color;
  }
  const float k = std::max(max_chroma, 0.0f) / chroma;
  return {color.l, color.a * k, color.b * k};
}

OkLab MixOkLab(const OkLab& from, const OkLab& to, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return {from.l + (to.l - from.l) * t, from.a + (to.a - from.a) * t,
          from.b + (to.b - from.b) * t};
}

SkColor MixInOkLab(SkColor from, SkColor to, float t) {
  return OkLabToSkColor(MixOkLab(SkColorToOkLab(from), SkColorToOkLab(to), t));
}

}  // namespace ahoi::themes
