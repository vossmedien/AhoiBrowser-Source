// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_RASTER_MAC_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_RASTER_MAC_H_

// Pixel work for the moving sail scene: the cut of the drawing into parts and
// water tiles, and the small images of light that the scene animates. Runs
// once per drawing or colour change, never per frame. Depends on Core
// Graphics and Core Animation only, so a measurement harness can use it.

#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#include "base/containers/span.h"

namespace ahoi::empty_state::sail {

// An alpha image placed in the drawing's pixels.
struct AlphaImage {
  std::vector<uint8_t> alpha;
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  bool empty() const { return alpha.empty(); }
};

// One water tile: the drawn water lines inside a column of one band. The
// tile is cut without overlap; the swell maps it onto the quad of its
// moved corners.
struct WaterTile {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
  AlphaImage ink;  // empty if the tile holds no line
  AlphaImage lit;  // the same lines under the moon's path of light
};

// The drawing cut into parts that move separately.
struct SailCut {
  int width = 0;
  int height = 0;
  // kWaterPart and kSailPart stay empty: they move as tiles.
  std::array<AlphaImage, kPartCount> parts;
  std::vector<uint8_t> water;  // full size
  std::vector<WaterTile> tiles;
  // The sails in a grid; each tile is mapped onto the quad that the wind
  // makes of its corners (SailDx). `lit` stays empty.
  std::vector<WaterTile> sail_tiles;
};

// `alpha` holds width x height bytes, row by row.
SailCut CutDrawing(base::span<const uint8_t> alpha, int width, int height);

// Premultiplied colour image placed in the drawing's pixels.
struct ColorImage {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  std::vector<float> rgba;  // premultiplied, 0 .. 1

  ColorImage(int x, int y, int width, int height);
  ColorImage(const ColorImage&);
  ColorImage(ColorImage&&);
  ColorImage& operator=(const ColorImage&);
  ColorImage& operator=(ColorImage&&);
  ~ColorImage();
  // Paints `color` with per-pixel `alpha(px, py)` over the image
  // (source-over); px, py are drawing pixels.
  template <typename AlphaAt>
  void Over(Rgb color, AlphaAt alpha) {
    OverIn(color, alpha, x, y, x + width, y + height);
  }
  // The same, limited to the drawing pixels [left, right) x [top, bottom).
  template <typename AlphaAt>
  void OverIn(Rgb color,
              AlphaAt alpha,
              int left,
              int top,
              int right,
              int bottom) {
    const int i0 = std::max(left - x, 0), i1 = std::min(right - x, width);
    const int j0 = std::max(top - y, 0), j1 = std::min(bottom - y, height);
    for (int j = j0; j < j1; ++j) {
      for (int i = i0; i < i1; ++i) {
        const float a = alpha(static_cast<float>(x + i) + 0.5f,
                              static_cast<float>(y + j) + 0.5f);
        if (a <= 0) {
          continue;
        }
        const size_t k = (static_cast<size_t>(j) * width + i) * 4;
        const float keep = 1 - a;
        rgba[k] = color.r * a + rgba[k] * keep;
        rgba[k + 1] = color.g * a + rgba[k + 1] * keep;
        rgba[k + 2] = color.b * a + rgba[k + 2] * keep;
        rgba[k + 3] = a + rgba[k + 3] * keep;
      }
    }
  }
  // An image for CALayer.contents; nil if it is empty.
  id CreateContents() const;
};

// `image` in a single colour, for CALayer.contents; nil if empty.
id CreateTintedContents(const AlphaImage& image, Rgb color);

// Alpha of `image` at drawing pixel (x, y), 0 outside.
float AlphaAt(const AlphaImage& image, int x, int y);

// sRGB components of `color`; black if it cannot be converted.
Rgb ToRgb(CGColorRef color);
CGColorRef CreateColor(Rgb color, float alpha);

// The transform that maps the rectangle (0, 0, width, height) onto the quad
// `corners` (top-left, top-right, bottom-right, bottom-left), as a
// projective CATransform3D for a layer anchored at its top-left corner.
CATransform3D QuadTransform(double width,
                            double height,
                            const std::array<Point, 4>& corners);

// Paths in local coordinates around (0, 0); the caller releases them.
CGPathRef CreateSparklePath(float size);
CGPathRef CreateGullPath(float span, double lift);
// The foam curl of the bow spray at `k` (0 .. 1) of its life, relative to
// the bow.
CGPathRef CreateCurlPath(int index, double k);
CGPathRef CreatePolygonPath(base::span<const Point> points);

// Soft light as in segel.js: radial, full inside its core, clear at the edge.
CAGradientLayer* CreateGlowLayer(const Glow& glow, Rgb color);

// The disc of the moon or sun around `center`, sharp (sail_scene_body.h).
CALayer* CreateBodyLayer(Point center,
                         float radius,
                         Rgb color,
                         float alpha,
                         bool moon);

// The sky behind the drawing (Palette::sky) over the whole scene; PlaceSky
// lays its stops onto the drawing's rows.
CAGradientLayer* CreateSkyLayer(const Palette& palette);
// `bounds` is the scene, `drawing` where the drawing of `source` size lands
// in it (top-left coordinates).
void PlaceSky(CAGradientLayer* sky,
              const Palette& palette,
              CGRect bounds,
              CGRect drawing,
              CGSize source);

// Specks painted into one image, each at `level` times its weight; `frame`
// receives where the image lies in drawing pixels.
id CreateSpeckContents(const std::vector<const Speck*>& specks,
                       const Palette& palette,
                       double level,
                       CGRect* frame);

}  // namespace ahoi::empty_state::sail

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_RASTER_MAC_H_
