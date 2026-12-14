// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/sail_scene_body.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace ahoi::empty_state::sail {

namespace {

// A mare as seen on the full moon from the north: centre and radii on the
// unit disc (y down) and how much it darkens.
struct Mare {
  float x;
  float y;
  float rx;
  float ry;
  float depth;
};

constexpr std::array<Mare, 8> kMaria = {{
    {-0.34f, -0.36f, 0.30f, 0.26f, 0.20f},  // Imbrium
    {0.17f, -0.33f, 0.17f, 0.16f, 0.22f},   // Serenitatis
    {0.32f, -0.05f, 0.22f, 0.18f, 0.20f},   // Tranquillitatis
    {0.64f, -0.22f, 0.11f, 0.09f, 0.24f},   // Crisium
    {-0.56f, 0.04f, 0.24f, 0.42f, 0.15f},   // Procellarum
    {-0.16f, 0.36f, 0.19f, 0.14f, 0.15f},   // Nubium
    {0.54f, 0.21f, 0.13f, 0.17f, 0.16f},    // Fecunditatis
    {0.00f, -0.08f, 0.10f, 0.09f, 0.10f},   // Vaporum
}};

// A fixed, fine grain (no randomness: the image is the same every time).
float Grain(int x, int y) {
  uint32_t h = static_cast<uint32_t>(x) * 374761393u +
               static_cast<uint32_t>(y) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.0f - 0.5f;
}

// Smooth value noise: the grain on a coarse grid, bilinearly blended.
float ValueNoise(float x, float y, int cell) {
  const float gx = x / cell;
  const float gy = y / cell;
  const int ix = static_cast<int>(std::floor(gx));
  const int iy = static_cast<int>(std::floor(gy));
  const float fx = SmoothStep(gx - ix, 0.0f, 1.0f);
  const float fy = SmoothStep(gy - iy, 0.0f, 1.0f);
  const float top = Grain(ix, iy) + (Grain(ix + 1, iy) - Grain(ix, iy)) * fx;
  const float bottom =
      Grain(ix, iy + 1) + (Grain(ix + 1, iy + 1) - Grain(ix, iy + 1)) * fx;
  return top + (bottom - top) * fy;
}

// The moon's brightness at (u, v) on the unit disc.
float MoonShade(float u, float v, int px, int py) {
  const float mu = std::sqrt(std::max(0.0f, 1 - u * u - v * v));
  float shade = 0.86f + 0.14f * mu;  // a soft limb, no hard ring
  // The maria: soft-edged and uneven, never blots.
  const float patchy = 0.75f + 0.9f * ValueNoise(px, py, 14);
  for (const Mare& mare : kMaria) {
    const float dx = (u - mare.x) / mare.rx;
    const float dy = (v - mare.y) / mare.ry;
    const float d =
        std::sqrt(dx * dx + dy * dy) + 0.35f * ValueNoise(px + 97, py + 31, 22);
    shade -= 0.62f * mare.depth * patchy * (1 - SmoothStep(d, 0.25f, 1.3f));
  }
  // A fine grain on the scale of a few pixels.
  shade += 0.03f * ValueNoise(px, py, 4) + 0.01f * Grain(px, py);
  return std::clamp(shade, 0.0f, 1.0f);
}

uint8_t ToByte(float value) {
  return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

}  // namespace

BodyImage RenderBody(Rgb color, float alpha, bool moon) {
  BodyImage image;
  const int radius = kBodyImageRadius;
  image.size = 2 * (radius + kBodyImageMargin);
  image.rgba.assign(static_cast<size_t>(image.size) * image.size * 4, 0);
  const float centre = image.size / 2.0f;
  for (int py = 0; py < image.size; ++py) {
    for (int px = 0; px < image.size; ++px) {
      const float x = px + 0.5f - centre;
      const float y = py + 0.5f - centre;
      const float distance = std::sqrt(x * x + y * y);
      // One pixel of antialiasing at the rim, otherwise solid.
      const float coverage = std::clamp(radius + 0.5f - distance, 0.0f, 1.0f);
      if (coverage <= 0) {
        continue;
      }
      const float u = x / radius;
      const float v = y / radius;
      Rgb c = color;
      if (moon) {
        const float shade = MoonShade(u, v, px, py);
        // The maria read slightly cool against the warm white highlands.
        c = {color.r * shade, color.g * shade,
             color.b * (shade + 0.04f * (1 - shade))};
      } else {
        // Low sun: paler at the top, deeper towards the horizon.
        const float warm = std::clamp((v + 1) / 2, 0.0f, 1.0f);
        const float mu = std::sqrt(std::max(0.0f, 1 - u * u - v * v));
        const float lift = 0.30f * (1 - warm) * (0.7f + 0.3f * mu);
        c = {color.r + (1 - color.r) * lift,
             (color.g + (1 - color.g) * lift) * (1 - 0.10f * warm),
             (color.b + (1 - color.b) * lift) * (1 - 0.22f * warm)};
      }
      const float a = alpha * coverage;
      const size_t at = (static_cast<size_t>(py) * image.size + px) * 4;
      image.rgba[at] = ToByte(c.r * a);
      image.rgba[at + 1] = ToByte(c.g * a);
      image.rgba[at + 2] = ToByte(c.b * a);
      image.rgba[at + 3] = ToByte(a);
    }
  }
  return image;
}

}  // namespace ahoi::empty_state::sail
