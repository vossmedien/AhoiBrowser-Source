// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BODY_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BODY_H_

#include <cstdint>
#include <vector>

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"

namespace ahoi::empty_state::sail {

// The disc of the moon (night) or the low sun (sunset), sharp at any display
// scale (#94, 22 Nov): a crisp, antialiased rim instead of a blurred one. The
// moon shows a quiet surface (its maria and a soft darkening towards the
// limb), the sun grows warmer towards the horizon. The soft light around the
// body stays with its glow (Palette::glow_radius). Shared by the still image
// and the moving scene, so both agree at rest.
struct BodyImage {
  // Square image, `size` pixels a side; the disc's radius is
  // kBodyImageRadius pixels, centred.
  int size = 0;
  // Premultiplied RGBA, row by row from the top.
  std::vector<uint8_t> rgba;
};

// Pixels per disc radius: fine enough for a 2x display at any fitted size.
inline constexpr int kBodyImageRadius = 96;
// Room around the rim for its antialiasing.
inline constexpr int kBodyImageMargin = 2;

BodyImage RenderBody(Rgb color, float alpha, bool moon);

// The image's half side in drawing pixels for a disc of `radius`.
inline float BodyImageHalfSide(float radius) {
  return radius * (kBodyImageRadius + kBodyImageMargin) /
         static_cast<float>(kBodyImageRadius);
}

}  // namespace ahoi::empty_state::sail

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BODY_H_
