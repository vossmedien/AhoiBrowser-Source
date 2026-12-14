// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_edge_hint_style.h"

#include <algorithm>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/color_utils.h"

namespace ahoi::sidebar {

SkColor EdgeHintColor(SkColor accent) {
  const SkColor opaque = SkColorSetA(accent, SK_AlphaOPAQUE);
  // Darken first until the colour holds against white, then lighten until it
  // holds against black. Both bounds can hold at once (any relative luminance
  // between 0.15 and 0.21), and lightening stops at the lower one, so the
  // first bound survives the second step.
  const SkColor against_white =
      color_utils::BlendForMinContrast(opaque, SK_ColorWHITE, SK_ColorBLACK,
                                       kEdgeHintMinimumOpaqueContrast)
          .color;
  return color_utils::BlendForMinContrast(against_white, SK_ColorBLACK,
                                          SK_ColorWHITE,
                                          kEdgeHintMinimumOpaqueContrast)
      .color;
}

EdgeHintLine ComputeEdgeHintLine(const gfx::Size& zone,
                                 bool trailing_edge,
                                 bool fullscreen,
                                 float approach,
                                 float presence,
                                 bool reduced_motion) {
  approach = std::clamp(approach, 0.0f, 1.0f);
  presence = std::clamp(presence, 0.0f, 1.0f);
  EdgeHintLine result;
  if (zone.IsEmpty()) {
    return result;
  }
  const float width =
      std::min<float>(kEdgeHintLineWidth, static_cast<float>(zone.width()));
  const float inset = std::min<float>(
      fullscreen ? kEdgeHintFullscreenInset : 0.0f, zone.width() - width);
  const float x = trailing_edge ? zone.width() - inset - width : inset;
  // Reduced motion changes only the opacity, the line keeps its length.
  const float stretch = reduced_motion ? 0.0f : approach;
  const float fraction =
      kEdgeHintRestHeightFraction +
      (kEdgeHintApproachHeightFraction - kEdgeHintRestHeightFraction) *
          stretch;
  const float height = zone.height() * fraction;
  const float y = (zone.height() - height) / 2.0f;
  result.line = gfx::RectF(x, y, width, height);
  result.glow = gfx::RectF(0.0f, y, zone.width(), height);
  result.opacity =
      presence * (kEdgeHintRestOpacity +
                  (kEdgeHintApproachOpacity - kEdgeHintRestOpacity) * approach);
  return result;
}

bool IsPointerApproachingEdgeHint(const gfx::Point& point,
                                  const gfx::Size& zone,
                                  bool trailing_edge) {
  if (point.y() < 0 || point.y() >= zone.height()) {
    return false;
  }
  const int distance = trailing_edge ? zone.width() - point.x() : point.x();
  return distance >= 0 && distance <= kEdgeHintApproachDistance;
}

}  // namespace ahoi::sidebar
