// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_PLACEMENT_H_
#define AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_PLACEMENT_H_

#include <optional>

#include "ahoi/browser/ui/media/pip_window_geometry.h"
#include "base/time/time.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace ahoi::pip {

// A pause in pointer movement longer than this before the release means the
// user put the window down instead of throwing it.
inline constexpr base::TimeDelta kFlingMaxIdle = base::Milliseconds(250);

// Pointer samples count as a drag only once the pointer left a square of
// this many DIPs around where it went down; AppKit announces a window move
// already when the button goes down on a draggable area, and a click must
// not move the window.
inline constexpr int kDragSlop = 3;

// Where the user put the floating video window (Z6, #82). It tells user drags
// from moves the browser makes itself, so only a window the user dragged and
// released snaps into a corner or parks at the edge. The window glue owns the
// timing: it reports drag evidence and calls OnMovesSettled() once the window
// has stopped moving and the button is up.
//
// Two kinds of drag evidence exist. On macOS the window server moves a window
// dragged by its background and tells the app only at the end, so the glue
// samples the pointer while the button is held after AppKit announced the
// move (OnUserDragSample). Moves reported while the button is held
// (OnWindowMoved) count as drag evidence too. The release velocity prefers
// pointer samples; the two are never mixed because they measure different
// points.
class PipWindowPlacement {
 public:
  PipWindowPlacement();
  ~PipWindowPlacement();

  // The window moved to `bounds`. `pointer_down` is true while the user
  // holds the primary pointer button, i.e. while they drag the window.
  void OnWindowMoved(const gfx::Rect& bounds,
                     base::TimeTicks now,
                     bool pointer_down);

  // The user drags the window and the pointer is at `pointer` (screen
  // coordinates, y down). Samples within kDragSlop of the first one are not
  // a drag yet.
  void OnUserDragSample(const gfx::Point& pointer, base::TimeTicks now);

  // True after a user drag until OnMovesSettled() or CancelPendingDrag().
  bool has_pending_drag() const { return has_pending_drag_; }

  // The user released the window at `bounds`. Returns the bounds to animate
  // to (a corner of `work_area`, or parked at an outer edge of
  // `screen_area`), or nothing when there was no user drag or the window is
  // already there.
  std::optional<gfx::Rect> OnMovesSettled(const gfx::Rect& bounds,
                                          const gfx::Rect& work_area,
                                          const gfx::Rect& screen_area,
                                          base::TimeTicks now);

  // Forget a drag without moving the window (the browser took over, e.g.
  // Chromium's forced tucking). The parked state stays.
  void CancelPendingDrag();

  bool is_parked() const { return parked_edge_ != ScreenEdge::kNone; }
  ScreenEdge parked_edge() const { return parked_edge_; }

  // A click on the parked handle: the bounds that bring the window back.
  gfx::Rect Unpark(const gfx::Rect& bounds, const gfx::Rect& work_area);

  // `bounds` adjusted so that a parked window stays parked after the browser
  // changed its size; unchanged when the window is not parked.
  gfx::Rect KeepParked(const gfx::Rect& bounds,
                       const gfx::Rect& screen_area) const;

  // Trackpad pinch. The scale accumulates over the whole gesture from the
  // bounds at its start, so slow pinches whose single steps are below a
  // pixel still resize the window. UpdatePinch() without BeginPinch() starts
  // the gesture at `current`.
  void BeginPinch(const gfx::Rect& bounds);
  gfx::Rect UpdatePinch(const gfx::Rect& current,
                        float magnification,
                        const gfx::Rect& work_area,
                        float aspect_ratio,
                        const gfx::Size& min_size,
                        const gfx::Size& max_size);
  void EndPinch();

  // Forget the drag, the pinch and the parked state.
  void Reset();

 private:
  // Velocity estimate from one kind of samples.
  struct MotionTracker {
    void AddSample(const gfx::Point& position, base::TimeTicks now);
    // The velocity if the last sample is recent enough to count as a throw.
    gfx::Vector2dF ReleaseVelocity(base::TimeTicks now) const;
    bool has_samples() const { return !last_time.is_null(); }

    gfx::Point last_position;
    base::TimeTicks last_time;
    gfx::Vector2dF velocity;
  };

  void ClearMotion();

  bool has_pending_drag_ = false;
  ScreenEdge parked_edge_ = ScreenEdge::kNone;
  MotionTracker pointer_motion_;
  MotionTracker window_motion_;
  std::optional<gfx::Point> drag_start_pointer_;

  std::optional<gfx::Rect> pinch_start_bounds_;
  float pinch_scale_ = 1.0f;
};

}  // namespace ahoi::pip

#endif  // AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_PLACEMENT_H_
