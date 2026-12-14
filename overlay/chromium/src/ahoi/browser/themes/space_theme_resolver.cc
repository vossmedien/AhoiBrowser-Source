// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme_resolver.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "ahoi/browser/themes/oklab.h"
#include "ui/gfx/color_utils.h"

namespace ahoi::themes {

namespace {

// Lightness band of the themed sidebar relative to the surface: a little
// darker than a light surface, a little lighter than a dark one, so the
// colour reads as colour without leaving the surface's tonal range.
constexpr float kLightBandOffset = -0.035f;
constexpr float kLightBandMin = 0.80f;
constexpr float kLightBandMax = 0.97f;
constexpr float kDarkBandOffset = 0.05f;
constexpr float kDarkBandMin = 0.16f;
constexpr float kDarkBandMax = 0.40f;
constexpr float kLightMaxChroma = 0.07f;
constexpr float kDarkMaxChroma = 0.06f;

// Each tightening step moves every tone this much towards the safe side and
// keeps this share of its chroma. 40 steps reach white from the light band
// and black from the dark band.
constexpr float kTightenLightnessStep = 0.01f;
constexpr float kTightenChromaKeep = 0.9f;
constexpr int kMaxTightenSteps = 40;

// Text darker than mid grey wants a lighter background and vice versa.
constexpr float kDarkTextLuminance = 0.18f;

// sRGB colours checked between two neighbouring stops (quarters).
constexpr int kInBetweenChecks = 4;

// The colour a painter shows at `t` between two stops: a plain per-channel
// sRGB blend, as Skia and Core Graphics interpolate gradients by default.
SkColor LerpSrgb(SkColor from, SkColor to, float t) {
  const auto lerp = [t](U8CPU a, U8CPU b) {
    return static_cast<U8CPU>(
        std::lround(static_cast<float>(a) +
                    (static_cast<float>(b) - static_cast<float>(a)) * t));
  };
  return SkColorSetRGB(lerp(SkColorGetR(from), SkColorGetR(to)),
                       lerp(SkColorGetG(from), SkColorGetG(to)),
                       lerp(SkColorGetB(from), SkColorGetB(to)));
}

// The colour a grain pixel can turn `background` into at `opacity`: grain
// mixes black and white specks, and the worst case for `text` is the speck
// that moves the background towards the text's own side.
SkColor WorstGrainPixel(SkColor background, SkColor text, float opacity) {
  if (opacity <= 0.0f) {
    return background;
  }
  const bool darker_text = color_utils::GetRelativeLuminance(text) <
                           color_utils::GetRelativeLuminance(background);
  const float extreme = darker_text ? 0.0f : 255.0f;
  const auto blend = [&](U8CPU channel) {
    return static_cast<U8CPU>(std::lround(
        static_cast<float>(channel) * (1.0f - opacity) + extreme * opacity));
  };
  return SkColorSetRGB(blend(SkColorGetR(background)),
                       blend(SkColorGetG(background)),
                       blend(SkColorGetB(background)));
}

ResolvedSpaceTheme Sample(const std::vector<OkLab>& tones,
                          float grain_opacity) {
  ResolvedSpaceTheme resolved;
  constexpr size_t kSamples = kSpaceThemeSamplesPerSegment;
  const size_t segments = tones.size() - 1;
  const size_t count = segments * kSamples + 1;
  resolved.colors.reserve(count);
  resolved.positions.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const size_t segment = std::min(i / kSamples, segments - 1);
    const float local = static_cast<float>(i - segment * kSamples) /
                        static_cast<float>(kSamples);
    resolved.colors.push_back(
        OkLabToSkColor(MixOkLab(tones[segment], tones[segment + 1], local)));
    resolved.positions.push_back(static_cast<float>(i) /
                                 static_cast<float>(count - 1));
  }
  resolved.grain_opacity = grain_opacity;
  return resolved;
}

}  // namespace

ResolvedSpaceTheme::ResolvedSpaceTheme() = default;
ResolvedSpaceTheme::ResolvedSpaceTheme(const ResolvedSpaceTheme&) = default;
ResolvedSpaceTheme& ResolvedSpaceTheme::operator=(const ResolvedSpaceTheme&) =
    default;
ResolvedSpaceTheme::ResolvedSpaceTheme(ResolvedSpaceTheme&&) = default;
ResolvedSpaceTheme& ResolvedSpaceTheme::operator=(ResolvedSpaceTheme&&) =
    default;
ResolvedSpaceTheme::~ResolvedSpaceTheme() = default;

std::optional<ResolvedSpaceTheme> ResolveSpaceTheme(
    const SpaceTheme& theme,
    const SpaceThemeSurface& surface,
    bool high_contrast) {
  const std::optional<SpaceTheme> normalized = NormalizeSpaceTheme(theme);
  if (high_contrast || !normalized.has_value() || !normalized->IsGradient()) {
    return std::nullopt;
  }

  const bool dark_text = color_utils::GetRelativeLuminance(
                             surface.primary_text) < kDarkTextLuminance;
  const float surface_lightness = SkColorToOkLab(surface.background).l;
  const float band_lightness =
      dark_text ? std::clamp(surface_lightness + kLightBandOffset,
                             kLightBandMin, kLightBandMax)
                : std::clamp(surface_lightness + kDarkBandOffset, kDarkBandMin,
                             kDarkBandMax);
  const float max_chroma = dark_text ? kLightMaxChroma : kDarkMaxChroma;
  const float safe_direction = dark_text ? 1.0f : -1.0f;

  std::vector<OkLab> tones;
  tones.reserve(normalized->stops.size());
  for (SkColor stop : normalized->stops) {
    const OkLab lab = SkColorToOkLab(stop);
    tones.push_back(
        LimitOkLabChroma({band_lightness, lab.a, lab.b}, max_chroma));
  }

  const float grain_opacity = kSpaceThemeMaxGrainOpacity *
                              static_cast<float>(normalized->grain_percent) /
                              static_cast<float>(kMaxSpaceThemeGrainPercent);
  for (int step = 0; step <= kMaxTightenSteps; ++step) {
    ResolvedSpaceTheme resolved = Sample(tones, grain_opacity);
    if (MinimumTextContrast(resolved, surface) >= kSpaceThemeMinTextContrast) {
      return resolved;
    }
    for (OkLab& tone : tones) {
      tone.l = std::clamp(tone.l + safe_direction * kTightenLightnessStep, 0.0f,
                          1.0f);
      tone.a *= kTightenChromaKeep;
      tone.b *= kTightenChromaKeep;
    }
  }
  return std::nullopt;
}

float MinimumTextContrast(const ResolvedSpaceTheme& resolved,
                          const SpaceThemeSurface& surface) {
  float minimum = 21.0f;
  const auto check = [&](SkColor color) {
    for (SkColor text : {surface.primary_text, surface.secondary_text}) {
      minimum = std::min(
          minimum,
          color_utils::GetContrastRatio(
              text, WorstGrainPixel(color, text, resolved.grain_opacity)));
    }
  };
  for (size_t i = 0; i < resolved.colors.size(); ++i) {
    check(resolved.colors[i]);
    if (i + 1 < resolved.colors.size()) {
      for (int k = 1; k < kInBetweenChecks; ++k) {
        check(LerpSrgb(resolved.colors[i], resolved.colors[i + 1],
                       static_cast<float>(k) / kInBetweenChecks));
      }
    }
  }
  return minimum;
}

}  // namespace ahoi::themes
