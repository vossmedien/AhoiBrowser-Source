// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_placement.h"

#include <cmath>
#include <cstdlib>

namespace ahoi::pip {
namespace {

// Samples further apart than this do not describe one continuous motion.
constexpr base::TimeDelta kMaxSampleGap = base::Milliseconds(100);

}  // namespace

void PipWindowPlacement::MotionTracker::AddSample(const gfx::Point& position,
                                                  base::TimeTicks now) {
  if (!last_time.is_null()) {
    const base::TimeDelta gap = now - last_time;
    if (gap.is_positive() && gap <= kMaxSampleGap) {
      const float seconds = static_cast<float>(gap.InSecondsF());
      velocity =
          gfx::Vector2dF((position.x() - last_position.x()) / seconds,
                         (position.y() - last_position.y()) / seconds);
    } else if (gap > kMaxSampleGap) {
      velocity = gfx::Vector2dF();
    }
  }
  last_position = position;
  last_time = now;
}

gfx::Vector2dF PipWindowPlacement::MotionTracker::ReleaseVelocity(
    base::TimeTicks now) const {
  if (last_time.is_null() || now - last_time > kFlingMaxIdle) {
    return gfx::Vector2dF();
  }
  return velocity;
}

PipWindowPlacement::PipWindowPlacement() = default;
PipWindowPlacement::~PipWindowPlacement() = default;

void PipWindowPlacement::OnWindowMoved(const gfx::Rect& bounds,
                                       base::TimeTicks now,
                                       bool pointer_down) {
  if (!pointer_down) {
    // The browser moved the window (animation, resize, display change).
    return;
  }
  has_pending_drag_ = true;
  // A user drag takes a parked window out of its parking spot.
  parked_edge_ = ScreenEdge::kNone;
  window_motion_.AddSample(bounds.origin(), now);
}

void PipWindowPlacement::OnUserDragSample(const gfx::Point& pointer,
                                          base::TimeTicks now) {
  pointer_motion_.AddSample(pointer, now);
  if (!drag_start_pointer_) {
    drag_start_pointer_ = pointer;
  }
  if (!has_pending_drag_ &&
      std::abs(pointer.x() - drag_start_pointer_->x()) < kDragSlop &&
      std::abs(pointer.y() - drag_start_pointer_->y()) < kDragSlop) {
    return;
  }
  has_pending_drag_ = true;
  parked_edge_ = ScreenEdge::kNone;
}

std::optional<gfx::Rect> PipWindowPlacement::OnMovesSettled(
    const gfx::Rect& bounds,
    const gfx::Rect& work_area,
    const gfx::Rect& screen_area,
    base::TimeTicks now) {
  if (!has_pending_drag_) {
    return std::nullopt;
  }
  has_pending_drag_ = false;

  const gfx::Vector2dF release_velocity =
      pointer_motion_.has_samples() ? pointer_motion_.ReleaseVelocity(now)
                                    : window_motion_.ReleaseVelocity(now);
  ClearMotion();

  gfx::Rect target;
  const ScreenEdge edge = EdgeForDrop(bounds, screen_area);
  if (edge != ScreenEdge::kNone) {
    parked_edge_ = edge;
    target = ParkedBounds(bounds, screen_area, edge);
  } else {
    parked_edge_ = ScreenEdge::kNone;
    target = SnapToNearestCorner(bounds, work_area, release_velocity);
  }
  if (target == bounds) {
    return std::nullopt;
  }
  return target;
}

void PipWindowPlacement::CancelPendingDrag() {
  has_pending_drag_ = false;
  ClearMotion();
}

gfx::Rect PipWindowPlacement::Unpark(const gfx::Rect& bounds,
                                     const gfx::Rect& work_area) {
  const ScreenEdge edge = parked_edge_;
  parked_edge_ = ScreenEdge::kNone;
  return UnparkedBounds(bounds, work_area, edge);
}

gfx::Rect PipWindowPlacement::KeepParked(const gfx::Rect& bounds,
                                         const gfx::Rect& screen_area) const {
  if (!is_parked()) {
    return bounds;
  }
  return ParkedBounds(bounds, screen_area, parked_edge_);
}

void PipWindowPlacement::BeginPinch(const gfx::Rect& bounds) {
  pinch_start_bounds_ = bounds;
  pinch_scale_ = 1.0f;
}

gfx::Rect PipWindowPlacement::UpdatePinch(const gfx::Rect& current,
                                          float magnification,
                                          const gfx::Rect& work_area,
                                          float aspect_ratio,
                                          const gfx::Size& min_size,
                                          const gfx::Size& max_size) {
  if (!pinch_start_bounds_ || pinch_start_bounds_->IsEmpty()) {
    BeginPinch(current);
  }
  if (pinch_start_bounds_->IsEmpty()) {
    return current;
  }
  const float step = 1.0f + magnification;
  if (step > 0.0f && std::isfinite(step)) {
    pinch_scale_ *= step;
  }
  const gfx::Rect result =
      ScaleKeepingCorner(*pinch_start_bounds_, work_area, pinch_scale_,
                         aspect_ratio, min_size, max_size);
  // Pinching past a limit must not store a scale the window cannot show,
  // or the way back would first have to undo the excess. Below a limit the
  // unrounded scale stays, so sub-pixel steps keep adding up.
  const float start_width = static_cast<float>(pinch_start_bounds_->width());
  if (std::fabs(static_cast<float>(result.width()) -
                start_width * pinch_scale_) > 1.0f) {
    pinch_scale_ = static_cast<float>(result.width()) / start_width;
  }
  return result;
}

void PipWindowPlacement::EndPinch() {
  pinch_start_bounds_.reset();
  pinch_scale_ = 1.0f;
}

void PipWindowPlacement::Reset() {
  has_pending_drag_ = false;
  parked_edge_ = ScreenEdge::kNone;
  ClearMotion();
  EndPinch();
}

void PipWindowPlacement::ClearMotion() {
  pointer_motion_ = MotionTracker();
  window_motion_ = MotionTracker();
  drag_start_pointer_.reset();
}

}  // namespace ahoi::pip
