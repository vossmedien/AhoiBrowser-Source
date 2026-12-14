// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/empty_state/sail_scene_raster_mac.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "ahoi/browser/ui/empty_state/sail_scene_body.h"

namespace ahoi::empty_state::sail {
namespace {

// Crops a full-size alpha to its ink within a box; empty without ink.
AlphaImage Crop(const std::vector<uint8_t>& full,
                int width,
                int left,
                int top,
                int right,
                int bottom) {
  int min_x = right, min_y = bottom, max_x = -1, max_y = -1;
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      if (full[static_cast<size_t>(y) * width + x]) {
        min_x = std::min(min_x, x);
        max_x = std::max(max_x, x);
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, y);
      }
    }
  }
  AlphaImage image;
  if (max_x < 0) {
    return image;
  }
  image.x = min_x;
  image.y = min_y;
  image.width = max_x - min_x + 1;
  image.height = max_y - min_y + 1;
  image.alpha.resize(static_cast<size_t>(image.width) * image.height);
  for (int y = 0; y < image.height; ++y) {
    std::copy_n(&full[static_cast<size_t>(y + min_y) * width + min_x],
                image.width,
                &image.alpha[static_cast<size_t>(y) * image.width]);
  }
  return image;
}

CGColorSpaceRef SrgbSpace() {
  static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  return space;
}

id CreateContentsFromPixels(std::vector<uint8_t>& pixels,
                            int width,
                            int height) {
  CGContextRef context = CGBitmapContextCreate(
      pixels.data(), width, height, 8, static_cast<size_t>(width) * 4,
      SrgbSpace(), kCGImageAlphaPremultipliedLast);
  if (!context) {
    return nil;
  }
  CGImageRef image = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  return (__bridge_transfer id)image;
}

uint8_t ToByte(float value) {
  return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

}  // namespace

SailCut CutDrawing(base::span<const uint8_t> alpha, int width, int height) {
  SailCut cut;
  cut.width = width;
  cut.height = height;
  std::array<std::vector<uint8_t>, kPartCount> full;
  for (auto& part : full) {
    part.assign(static_cast<size_t>(width) * height, 0);
  }
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const uint8_t a = alpha[static_cast<size_t>(y) * width + x];
      if (!a) {
        continue;
      }
      const auto weights =
          PartWeights(static_cast<float>(x), static_cast<float>(y));
      for (size_t p = 0; p < kPartCount; ++p) {
        full[p][static_cast<size_t>(y) * width + x] =
            static_cast<uint8_t>(a * weights[p] + 0.5f);
      }
    }
  }
  for (size_t p = 0; p < kPartCount; ++p) {
    if (p != kWaterPart && p != kSailPart) {
      cut.parts[p] = Crop(full[p], width, 0, 0, width, height);
    }
  }
  cut.water = std::move(full[kWaterPart]);

  // Sail tiles: a grid over the sail region and its soft border.
  const int sail_left = std::max(0, kSailRegion.x - kSailFeather / 2);
  const int sail_top = std::max(0, kSailRegion.y - kSailFeather / 2);
  const int sail_right =
      std::min(width, kSailRegion.x + kSailRegion.width + kSailFeather / 2);
  const int sail_bottom =
      std::min(height, kSailRegion.y + kSailRegion.height + kSailFeather / 2);
  for (int row = 0; row < kSailRows && sail_bottom > sail_top; ++row) {
    for (int column = 0; column < kSailColumns && sail_right > sail_left;
         ++column) {
      WaterTile tile;
      tile.left = sail_left + (sail_right - sail_left) * column / kSailColumns;
      tile.right =
          sail_left + (sail_right - sail_left) * (column + 1) / kSailColumns;
      tile.top = sail_top + (sail_bottom - sail_top) * row / kSailRows;
      tile.bottom = sail_top + (sail_bottom - sail_top) * (row + 1) / kSailRows;
      tile.ink = Crop(full[kSailPart], width, tile.left, tile.top, tile.right,
                      tile.bottom);
      if (!tile.ink.empty()) {
        cut.sail_tiles.push_back(std::move(tile));
      }
    }
  }

  // Water tiles: columns across the bands, without overlap.
  std::vector<uint8_t> lit(cut.water.size(), 0);
  for (int y = kWaveBandEdges.front(); y < std::min(height, 900); ++y) {
    for (int x = 0; x < width; ++x) {
      const size_t i = static_cast<size_t>(y) * width + x;
      if (cut.water[i]) {
        lit[i] = static_cast<uint8_t>(
            cut.water[i] * LitMaskAt(x + 0.5f, y + 0.5f) + 0.5f);
      }
    }
  }
  for (size_t band = 0; band + 1 < kWaveBandEdges.size(); ++band) {
    const int top = kWaveBandEdges[band];
    const int bottom = std::min(height, kWaveBandEdges[band + 1]);
    for (int left = 0; left < width && top < bottom; left += kWaveColumnWidth) {
      WaterTile tile;
      tile.left = left;
      tile.top = top;
      tile.right = std::min(width, left + kWaveColumnWidth);
      tile.bottom = bottom;
      tile.ink = Crop(cut.water, width, tile.left, top, tile.right, bottom);
      tile.lit = Crop(lit, width, tile.left, top, tile.right, bottom);
      cut.tiles.push_back(std::move(tile));
    }
  }
  return cut;
}

ColorImage::ColorImage(int x, int y, int width, int height)
    : x(x),
      y(y),
      width(std::max(0, width)),
      height(std::max(0, height)),
      rgba(static_cast<size_t>(std::max(0, width)) * std::max(0, height) * 4,
           0.0f) {}

ColorImage::ColorImage(const ColorImage&) = default;
ColorImage::ColorImage(ColorImage&&) = default;
ColorImage& ColorImage::operator=(const ColorImage&) = default;
ColorImage& ColorImage::operator=(ColorImage&&) = default;
ColorImage::~ColorImage() = default;

id ColorImage::CreateContents() const {
  if (rgba.empty()) {
    return nil;
  }
  std::vector<uint8_t> pixels(rgba.size());
  for (size_t i = 0; i < rgba.size(); ++i) {
    pixels[i] = ToByte(rgba[i]);
  }
  return CreateContentsFromPixels(pixels, width, height);
}

id CreateTintedContents(const AlphaImage& image, Rgb color) {
  if (image.empty()) {
    return nil;
  }
  std::vector<uint8_t> pixels(image.alpha.size() * 4);
  for (size_t i = 0; i < image.alpha.size(); ++i) {
    const float a = image.alpha[i] / 255.0f;
    pixels[i * 4 + 0] = ToByte(color.r * a);
    pixels[i * 4 + 1] = ToByte(color.g * a);
    pixels[i * 4 + 2] = ToByte(color.b * a);
    pixels[i * 4 + 3] = image.alpha[i];
  }
  return CreateContentsFromPixels(pixels, image.width, image.height);
}

float AlphaAt(const AlphaImage& image, int x, int y) {
  const int i = x - image.x, j = y - image.y;
  if (i < 0 || j < 0 || i >= image.width || j >= image.height) {
    return 0;
  }
  return image.alpha[static_cast<size_t>(j) * image.width + i] / 255.0f;
}

Rgb ToRgb(CGColorRef color) {
  Rgb rgb{0, 0, 0};
  if (!color) {
    return rgb;
  }
  CGColorRef srgb = CGColorCreateCopyByMatchingToColorSpace(
      SrgbSpace(), kCGRenderingIntentDefault, color, nullptr);
  if (!srgb) {
    return rgb;
  }
  if (CGColorGetNumberOfComponents(srgb) >= 3) {
    NSColor* components = [NSColor colorWithCGColor:srgb];
    rgb = {static_cast<float>(components.redComponent),
           static_cast<float>(components.greenComponent),
           static_cast<float>(components.blueComponent)};
  }
  CGColorRelease(srgb);
  return rgb;
}

CGColorRef CreateColor(Rgb color, float alpha) {
  return CGColorCreateSRGB(color.r, color.g, color.b,
                           std::clamp(alpha, 0.0f, 1.0f));
}

CATransform3D QuadTransform(double width,
                            double height,
                            const std::array<Point, 4>& q) {
  // Unit square to quad (Heckbert): x = (a u + b v + c) / (g u + h v + 1).
  const double x0 = q[0].x, y0 = q[0].y, x1 = q[1].x, y1 = q[1].y;
  const double x2 = q[2].x, y2 = q[2].y, x3 = q[3].x, y3 = q[3].y;
  const double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
  double a, b, d, e, g = 0, h = 0;
  if (std::fabs(sx) < 1e-9 && std::fabs(sy) < 1e-9) {
    a = x1 - x0;
    b = x2 - x1;
    d = y1 - y0;
    e = y2 - y1;
  } else {
    const double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2;
    const double den = dx1 * dy2 - dx2 * dy1;
    g = (sx * dy2 - dx2 * sy) / den;
    h = (dx1 * sy - sx * dy1) / den;
    a = x1 - x0 + g * x1;
    b = x3 - x0 + h * x3;
    d = y1 - y0 + g * y1;
    e = y3 - y0 + h * y3;
  }
  // Core Animation multiplies row vectors: [x y z 1] * M.
  CATransform3D m = CATransform3DIdentity;
  m.m11 = a / width;
  m.m21 = b / height;
  m.m41 = x0;
  m.m12 = d / width;
  m.m22 = e / height;
  m.m42 = y0;
  m.m14 = g / width;
  m.m24 = h / height;
  m.m44 = 1;
  return m;
}

CGPathRef CreateSparklePath(float size) {
  const auto corners = SparkleCorners(size);
  return CreatePolygonPath(corners);
}

CGPathRef CreateGullPath(float span, double lift) {
  CGMutablePathRef path = CGPathCreateMutable();
  const double s = span;
  CGPathMoveToPoint(path, nullptr, -s, -lift);
  CGPathAddQuadCurveToPoint(path, nullptr, -s * 0.45, -lift - s * 0.38, 0, 0);
  CGPathAddQuadCurveToPoint(path, nullptr, s * 0.45, -lift - s * 0.38, s,
                            -lift);
  return path;
}

CGPathRef CreateCurlPath(int index, double k) {
  CGMutablePathRef path = CGPathCreateMutable();
  const double rx = 18 + 40 * k;
  const double ry = (9 + 14 * k) * (1 - 0.45 * k);
  const CGAffineTransform m =
      CGAffineTransformMake(rx, 0, 0, ry, 22 + 60 * k + 16 * index, 8);
  CGPathAddRelativeArc(path, &m, 0, 0, 1, kTau / 2 * 1.12,
                       kTau * 0.96 - kTau / 2 * 1.12);
  return path;
}

CGPathRef CreatePolygonPath(base::span<const Point> points) {
  CGMutablePathRef path = CGPathCreateMutable();
  for (size_t i = 0; i < points.size(); ++i) {
    if (i == 0) {
      CGPathMoveToPoint(path, nullptr, points[i].x, points[i].y);
    } else {
      CGPathAddLineToPoint(path, nullptr, points[i].x, points[i].y);
    }
  }
  CGPathCloseSubpath(path);
  return path;
}

// Soft light as in segel.js: radial, full inside its core, clear at the edge.
CAGradientLayer* CreateGlowLayer(const Glow& glow, Rgb color) {
  CAGradientLayer* layer = [CAGradientLayer layer];
  layer.type = kCAGradientLayerRadial;
  layer.frame = CGRectMake(glow.center.x - glow.rx, glow.center.y - glow.ry,
                           2 * glow.rx, 2 * glow.ry);
  layer.startPoint = CGPointMake(0.5, 0.5);
  layer.endPoint = CGPointMake(1, 1);
  NSMutableArray* colors = [NSMutableArray array];
  NSMutableArray* locations = [NSMutableArray array];
  for (const auto& [at, factor] : GlowStops(glow.core)) {
    CGColorRef c = CreateColor(color, glow.alpha * factor);
    [colors addObject:(__bridge id)c];
    CGColorRelease(c);
    [locations addObject:@(at)];
  }
  layer.colors = colors;
  layer.locations = locations;
  return layer;
}

CALayer* CreateBodyLayer(Point center,
                         float radius,
                         Rgb color,
                         float alpha,
                         bool moon) {
  BodyImage body = RenderBody(color, alpha, moon);
  CALayer* layer = [CALayer layer];
  const float half = BodyImageHalfSide(radius);
  layer.frame =
      CGRectMake(center.x - half, center.y - half, 2 * half, 2 * half);
  layer.contents = CreateContentsFromPixels(body.rgba, body.size, body.size);
  // Drawn from a finer image than the screen needs: sharp at any scale.
  layer.minificationFilter = kCAFilterTrilinear;
  layer.magnificationFilter = kCAFilterLinear;
  return layer;
}

CAGradientLayer* CreateSkyLayer(const Palette& palette) {
  CAGradientLayer* layer = [CAGradientLayer layer];
  layer.anchorPoint = CGPointZero;
  layer.startPoint = CGPointMake(0.5, 0);
  layer.endPoint = CGPointMake(0.5, 1);
  NSMutableArray* colors = [NSMutableArray array];
  for (const SkyStop& stop : palette.sky) {
    CGColorRef c = CreateColor(stop.color, stop.alpha);
    [colors addObject:(__bridge id)c];
    CGColorRelease(c);
  }
  layer.colors = colors;
  return layer;
}

void PlaceSky(CAGradientLayer* sky,
              const Palette& palette,
              CGRect bounds,
              CGRect drawing,
              CGSize source) {
  if (!sky || bounds.size.height <= 0 || source.height <= 0) {
    return;
  }
  sky.frame = bounds;
  const double scale = drawing.size.height / source.height;
  NSMutableArray* locations = [NSMutableArray array];
  double last = 0;
  for (const SkyStop& stop : palette.sky) {
    const double y = drawing.origin.y + stop.y * scale - bounds.origin.y;
    last = std::clamp(y / bounds.size.height, last, 1.0);
    [locations addObject:@(last)];
  }
  sky.locations = locations;
}

namespace {

// Antialiased ellipse coverage at (x, y), 4 x 4 samples per pixel.
float EllipseCoverage(const Speck& s, float x, float y) {
  int inside = 0;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      const float dx = (x - 0.5f + (i + 0.5f) / 4 - s.x) / s.len;
      const float dy = (y - 0.5f + (j + 0.5f) / 4 - s.y) / s.thick;
      inside += dx * dx + dy * dy <= 1;
    }
  }
  return inside / 16.0f;
}

}  // namespace

// Specks painted into one image, each at `level` times its weight.
id CreateSpeckContents(const std::vector<const Speck*>& specks,
                       const Palette& palette,
                       double level,
                       CGRect* frame) {
  float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
  for (const Speck* s : specks) {
    left = std::min(left, s->x - s->len - 1);
    right = std::max(right, s->x + s->len + 1);
    top = std::min(top, s->y - s->thick - 1);
    bottom = std::max(bottom, s->y + s->thick + 1);
  }
  const int x = static_cast<int>(std::floor(left));
  const int y = static_cast<int>(std::floor(top));
  ColorImage image(x, y, static_cast<int>(std::ceil(right)) - x,
                   static_cast<int>(std::ceil(bottom)) - y);
  for (const Speck* s : specks) {
    const float a = static_cast<float>(level * SpeckWeight(*s));
    image.OverIn(
        palette.speck[s->tone],
        [&](float px, float py) { return a * EllipseCoverage(*s, px, py); },
        static_cast<int>(std::floor(s->x - s->len - 1)),
        static_cast<int>(std::floor(s->y - s->thick - 1)),
        static_cast<int>(std::ceil(s->x + s->len + 1)),
        static_cast<int>(std::ceil(s->y + s->thick + 1)));
  }
  *frame = CGRectMake(x, y, image.width, image.height);
  return image.CreateContents();
}

}  // namespace ahoi::empty_state::sail
