// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_THEMES_OKLAB_H_
#define AHOI_BROWSER_THEMES_OKLAB_H_

#include "third_party/skia/include/core/SkColor.h"

namespace ahoi::themes {

// A colour in Björn Ottosson's OKLab space (2020). `l` is perceptual
// lightness in [0, 1]; `a` and `b` are the green-red and blue-yellow axes.
// Mixing in OKLab keeps the midpoint of two saturated opposites colourful
// instead of the grey that an sRGB blend produces.
struct OkLab {
  float l = 0.0f;
  float a = 0.0f;
  float b = 0.0f;

  bool operator==(const OkLab&) const = default;
};

// Converts linear-light sRGB components. Values outside [0, 1] (extended
// sRGB, as Arc stores them) are accepted and stay out of gamut until
// OkLabToSkColor() maps them back.
OkLab LinearSrgbToOkLab(float r, float g, float b);

// Converts an sRGB colour; alpha is ignored.
OkLab SkColorToOkLab(SkColor color);

// Converts back to an opaque sRGB colour. An out-of-gamut colour keeps its
// lightness and hue and loses chroma until it fits, so the result never
// shifts hue the way per-channel clipping does.
SkColor OkLabToSkColor(const OkLab& color);

// Chroma (distance from the neutral axis).
float OkLabChroma(const OkLab& color);

// Returns `color` with its chroma limited to `max_chroma`, hue kept.
OkLab LimitOkLabChroma(const OkLab& color, float max_chroma);

// Linear interpolation in OKLab; `t` is clamped to [0, 1].
OkLab MixOkLab(const OkLab& from, const OkLab& to, float t);

// Convenience: blends two sRGB colours in OKLab and returns opaque sRGB.
SkColor MixInOkLab(SkColor from, SkColor to, float t);

}  // namespace ahoi::themes

#endif  // AHOI_BROWSER_THEMES_OKLAB_H_
