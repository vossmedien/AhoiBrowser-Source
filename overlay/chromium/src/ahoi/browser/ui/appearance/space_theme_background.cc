// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_background.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "ahoi/browser/ui/appearance/space_theme_transition.h"
#include "base/check.h"
#include "base/no_destructor.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"

namespace ahoi::appearance {

namespace {

// Integer hash (lowbias32) for a stable per-pixel noise value.
uint32_t Hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}

SkBitmap CreateGrainBitmap() {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(kSpaceThemeGrainTileSize, kSpaceThemeGrainTileSize,
                        /*isOpaque=*/false);
  for (int y = 0; y < kSpaceThemeGrainTileSize; ++y) {
    for (int x = 0; x < kSpaceThemeGrainTileSize; ++x) {
      const uint32_t noise = Hash(static_cast<uint32_t>(
          y * kSpaceThemeGrainTileSize + x + 0x9E3779B9U));
      const U8CPU shade = (noise & 1u) ? 0xFF : 0x00;
      const U8CPU alpha = (noise >> 8) & 0xFF;
      *bitmap.getAddr32(x, y) = SkPreMultiplyARGB(alpha, shade, shade, shade);
    }
  }
  bitmap.setImmutable();
  return bitmap;
}

SkAlpha ToAlpha(float opacity) {
  return static_cast<SkAlpha>(
      std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
}

}  // namespace

const gfx::ImageSkia& GetSpaceThemeGrainTile() {
  static const base::NoDestructor<gfx::ImageSkia> tile(
      gfx::ImageSkia::CreateFrom1xBitmap(CreateGrainBitmap()));
  return *tile;
}

void PaintSpaceTheme(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float corner_radius,
                     const themes::ResolvedSpaceTheme& theme,
                     float alpha) {
  CHECK_GE(theme.colors.size(), 2u);
  CHECK_EQ(theme.colors.size(), theme.positions.size());
  alpha = std::clamp(alpha, 0.0f, 1.0f);
  if (bounds.IsEmpty() || alpha <= 0.0f) {
    return;
  }

  gfx::ScopedCanvas scoped(canvas);
  if (corner_radius > 0.0f) {
    canvas->ClipPath(
        SkPath::RRect(gfx::RectFToSkRect(bounds), corner_radius, corner_radius),
        /*do_anti_alias=*/true);
  }

  std::vector<SkColor4f> colors;
  colors.reserve(theme.colors.size());
  for (SkColor color : theme.colors) {
    SkColor4f color4f = SkColor4f::FromColor(color);
    color4f.fA = alpha;
    colors.push_back(color4f);
  }
  const SkPoint points[2] = {SkPoint::Make(bounds.x(), bounds.y()),
                             SkPoint::Make(bounds.x(), bounds.bottom())};
  cc::PaintFlags flags;
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors.data(), theme.positions.data(),
      static_cast<int>(colors.size()), SkTileMode::kClamp));
  canvas->DrawRect(bounds, flags);

  const float grain_alpha = theme.grain_opacity * alpha;
  if (grain_alpha > 0.0f) {
    const gfx::Rect grain_bounds = gfx::ToEnclosingRect(bounds);
    canvas->SaveLayerAlpha(ToAlpha(grain_alpha), grain_bounds);
    canvas->TileImageInt(GetSpaceThemeGrainTile(), grain_bounds.x(),
                         grain_bounds.y(), grain_bounds.width(),
                         grain_bounds.height());
    canvas->Restore();
  }
}

SpaceThemeBackground::SpaceThemeBackground(
    const SpaceThemeTransition* transition,
    float corner_radius)
    : transition_(transition), corner_radius_(corner_radius) {
  CHECK(transition_);
}

SpaceThemeBackground::~SpaceThemeBackground() = default;

void SpaceThemeBackground::Paint(gfx::Canvas* canvas, views::View* view) const {
  const gfx::RectF bounds(view->GetLocalBounds());
  for (const SpaceThemeLayer& layer : transition_->layers()) {
    PaintSpaceTheme(canvas, bounds, corner_radius_, *layer.theme, layer.alpha);
  }
}

}  // namespace ahoi::appearance
