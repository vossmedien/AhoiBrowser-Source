// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_GEOMETRY_H_
#define AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_GEOMETRY_H_

#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d_f.h"

// Geometry of the floating video window (Z6, #82): snapping into the nearest
// corner, parking at the left or right screen edge with a narrow handle, and
// scaling with a fixed aspect ratio. Pure functions of screen rectangles; the
// window glue lives in patch 0161-ahoi-pip-window-corners-edge-pinch.patch.
//
// `work_area` is the work area of the display the window belongs to.
// `screen_area` is the union of the work areas that the window could reach
// by moving only horizontally; parking happens only at its outer edges, so a
// window dragged onto a neighboring display is not parked.

namespace ahoi::pip {

// Gap between a snapped window and the work area edges.
inline constexpr int kCornerMargin = 16;
// Width of the strip that stays on screen when the window is parked.
inline constexpr int kEdgeHandleWidth = 28;
// Fraction of the window width that must hang over an outer edge on release
// for the window to park there.
inline constexpr float kParkOverhangFraction = 0.4f;
// How far a fling carries the window's center: release velocity times this
// many seconds decides the corner.
inline constexpr float kFlingProjectionSeconds = 0.18f;

enum class ScreenEdge {
  kNone,
  kLeft,
  kRight,
};

// Bounds of `window` moved into the corner of `work_area` that its center
// (carried forward by `release_velocity`, in pixels per second) is closest
// to. The size is kept unless it does not fit.
gfx::Rect SnapToNearestCorner(const gfx::Rect& window,
                              const gfx::Rect& work_area,
                              const gfx::Vector2dF& release_velocity);

// The outer edge of `screen_area` that `window` was dropped over, or kNone.
ScreenEdge EdgeForDrop(const gfx::Rect& window, const gfx::Rect& screen_area);

// Bounds that leave only a kEdgeHandleWidth strip of `window` visible at
// `edge` of `screen_area`; the vertical position is kept within the screen.
gfx::Rect ParkedBounds(const gfx::Rect& window,
                       const gfx::Rect& screen_area,
                       ScreenEdge edge);

// Bounds that bring a window parked at `edge` back into the corner of
// `work_area` on that side that is vertically closest.
gfx::Rect UnparkedBounds(const gfx::Rect& parked,
                         const gfx::Rect& work_area,
                         ScreenEdge edge);

// Bounds of `window` scaled by `scale` with the fixed `aspect_ratio`
// (width / height; the window's own ratio when not positive), clamped to
// `min_size`, `max_size` and `work_area`. The window corner that faces the
// nearest work area corner stays where it is, so a snapped window stays
// snapped while it grows or shrinks.
gfx::Rect ScaleKeepingCorner(const gfx::Rect& window,
                             const gfx::Rect& work_area,
                             float scale,
                             float aspect_ratio,
                             const gfx::Size& min_size,
                             const gfx::Size& max_size);

}  // namespace ahoi::pip

#endif  // AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_GEOMETRY_H_
