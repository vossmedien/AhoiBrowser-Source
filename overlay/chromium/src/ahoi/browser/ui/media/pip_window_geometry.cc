// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ahoi::pip {
namespace {

// Like std::clamp, but `low` wins when the range is empty (a window larger
// than the area it is clamped into stays at the area's start).
int ClampToRange(int value, int low, int high) {
  return std::max(low, std::min(value, high));
}

float HorizontalCenter(const gfx::Rect& rect) {
  return rect.x() + rect.width() / 2.0f;
}

float VerticalCenter(const gfx::Rect& rect) {
  return rect.y() + rect.height() / 2.0f;
}

// Places a window of `size` into the chosen corner of `work_area`.
gfx::Rect CornerBounds(const gfx::Size& size,
                       const gfx::Rect& work_area,
                       bool left,
                       bool top) {
  const int x = left ? work_area.x() + kCornerMargin
                     : work_area.right() - size.width() - kCornerMargin;
  const int y = top ? work_area.y() + kCornerMargin
                    : work_area.bottom() - size.height() - kCornerMargin;
  return gfx::Rect(std::max(x, work_area.x()), std::max(y, work_area.y()),
                   size.width(), size.height());
}

}  // namespace

gfx::Rect SnapToNearestCorner(const gfx::Rect& window,
                              const gfx::Rect& work_area,
                              const gfx::Vector2dF& release_velocity) {
  const float center_x = HorizontalCenter(window) +
                         release_velocity.x() * kFlingProjectionSeconds;
  const float center_y = VerticalCenter(window) +
                         release_velocity.y() * kFlingProjectionSeconds;
  return CornerBounds(window.size(), work_area,
                      /*left=*/center_x < HorizontalCenter(work_area),
                      /*top=*/center_y < VerticalCenter(work_area));
}

ScreenEdge EdgeForDrop(const gfx::Rect& window, const gfx::Rect& screen_area) {
  if (window.width() <= 0 || screen_area.IsEmpty()) {
    return ScreenEdge::kNone;
  }
  const int threshold =
      static_cast<int>(std::lround(window.width() * kParkOverhangFraction));
  if (screen_area.x() - window.x() >= threshold) {
    return ScreenEdge::kLeft;
  }
  if (window.right() - screen_area.right() >= threshold) {
    return ScreenEdge::kRight;
  }
  return ScreenEdge::kNone;
}

gfx::Rect ParkedBounds(const gfx::Rect& window,
                       const gfx::Rect& screen_area,
                       ScreenEdge edge) {
  if (edge == ScreenEdge::kNone) {
    return window;
  }
  const int x = edge == ScreenEdge::kLeft
                    ? screen_area.x() + kEdgeHandleWidth - window.width()
                    : screen_area.right() - kEdgeHandleWidth;
  const int y = ClampToRange(window.y(), screen_area.y(),
                             screen_area.bottom() - window.height());
  return gfx::Rect(x, y, window.width(), window.height());
}

gfx::Rect UnparkedBounds(const gfx::Rect& parked,
                         const gfx::Rect& work_area,
                         ScreenEdge edge) {
  if (edge == ScreenEdge::kNone) {
    return SnapToNearestCorner(parked, work_area, gfx::Vector2dF());
  }
  return CornerBounds(parked.size(), work_area,
                      /*left=*/edge == ScreenEdge::kLeft,
                      /*top=*/VerticalCenter(parked) <
                          VerticalCenter(work_area));
}

gfx::Rect ScaleKeepingCorner(const gfx::Rect& window,
                             const gfx::Rect& work_area,
                             float scale,
                             float aspect_ratio,
                             const gfx::Size& min_size,
                             const gfx::Size& max_size) {
  if (window.IsEmpty() || !(scale > 0.0f) || !std::isfinite(scale)) {
    return window;
  }
  const float aspect = aspect_ratio > 0.0f
                           ? aspect_ratio
                           : static_cast<float>(window.width()) /
                                 static_cast<float>(window.height());

  // All limits expressed as a width at the fixed aspect ratio.
  constexpr float kUnbounded = std::numeric_limits<float>::max();
  const float min_width =
      std::max(static_cast<float>(min_size.width()),
               static_cast<float>(min_size.height()) * aspect);
  float max_width = kUnbounded;
  if (max_size.width() > 0) {
    max_width = std::min(max_width, static_cast<float>(max_size.width()));
  }
  if (max_size.height() > 0) {
    max_width =
        std::min(max_width, static_cast<float>(max_size.height()) * aspect);
  }
  if (!work_area.IsEmpty()) {
    max_width = std::min(
        max_width, static_cast<float>(work_area.width() - 2 * kCornerMargin));
    max_width = std::min(
        max_width,
        static_cast<float>(work_area.height() - 2 * kCornerMargin) * aspect);
  }
  max_width = std::max(max_width, min_width);

  const float width =
      std::clamp(static_cast<float>(window.width()) * scale, min_width,
                 max_width);
  const int new_width = std::max(1, static_cast<int>(std::lround(width)));
  const int new_height =
      std::max(1, static_cast<int>(std::lround(width / aspect)));

  // Keep the window corner that faces the nearest work area corner.
  const bool keep_left = HorizontalCenter(window) < HorizontalCenter(work_area);
  const bool keep_top = VerticalCenter(window) < VerticalCenter(work_area);
  int x = keep_left ? window.x() : window.right() - new_width;
  int y = keep_top ? window.y() : window.bottom() - new_height;
  if (!work_area.IsEmpty()) {
    x = ClampToRange(x, work_area.x(), work_area.right() - new_width);
    y = ClampToRange(y, work_area.y(), work_area.bottom() - new_height);
  }
  return gfx::Rect(x, y, new_width, new_height);
}

}  // namespace ahoi::pip
