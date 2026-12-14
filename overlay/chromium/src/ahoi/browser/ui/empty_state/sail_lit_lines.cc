// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/sail_lit_lines.h"

#include <algorithm>

#include "third_party/skia/include/core/SkColor.h"

namespace ahoi::empty_state {

// The drawn lines under the moon's path of light, in the palette's lit
// colour (sail::LitMaskAt); `region` receives where the image lies in
// drawing pixels.
gfx::ImageSkia CreateLitLines(const SkBitmap& drawing,
                              sail::Rgb lit,
                              gfx::Rect* region) {
  int left = drawing.width(), top = drawing.height(), right = 0, bottom = 0;
  for (const sail::Glow& glow : sail::kLitGlows) {
    left = std::min(left, static_cast<int>(glow.center.x - glow.rx));
    top = std::min(top, static_cast<int>(glow.center.y - glow.ry));
    right = std::max(right, static_cast<int>(glow.center.x + glow.rx) + 1);
    bottom = std::max(bottom, static_cast<int>(glow.center.y + glow.ry) + 1);
  }
  left = std::max(left, 0);
  top = std::max(top, 0);
  right = std::min(right, drawing.width());
  bottom = std::min(bottom, drawing.height());
  if (right <= left || bottom <= top) {
    return gfx::ImageSkia();
  }
  SkBitmap bitmap;
  bitmap.allocN32Pixels(right - left, bottom - top);
  bitmap.eraseColor(SK_ColorTRANSPARENT);
  const auto byte = [](float value) {
    return static_cast<U8CPU>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
  };
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      const float alpha =
          drawing.getAlphaf(x, y) * sail::LitMaskAt(x + 0.5f, y + 0.5f);
      if (alpha <= 0.0f) {
        continue;
      }
      *bitmap.getAddr32(x - left, y - top) =
          SkPreMultiplyARGB(byte(alpha), byte(lit.r), byte(lit.g), byte(lit.b));
    }
  }
  *region = gfx::Rect(left, top, right - left, bottom - top);
  return gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
}

// The empty window's sail background (design D). Views paints the still
// image of "reduce motion": the night or sunset sky, the drawing, the moon or
// sun with glow and halo (no rings, no edge line), its path of light with the
// lit lines, a little glitter and, at night, the stars. On macOS a native Core
// Animation scene (SailSceneHost) shows the same image in motion above it while

}  // namespace ahoi::empty_state
