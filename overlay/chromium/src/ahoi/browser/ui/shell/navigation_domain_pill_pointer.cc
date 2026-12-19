// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"

#include "base/location.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/controls/button/image_button.h"

namespace ahoi {

void NavigationDomainPillView::SetFrameHeight(int height) {
  if (frame_height_ != height) {
    Disengage();
    frame_height_ = height;
  }
}

bool NavigationDomainPillView::GetHitTestMask(SkPath* mask) const {
  // A passive identity is paint only. Even before the first move or during
  // the fade, the page owns its entire first line, including under Copy.
  const bool interactive = peeking_ && has_badge();
  const float w = interactive ? BadgeBounds().width() : kDomainPillSeamWidth;
  const int h = interactive ? kDomainPillHoverHeight : frame_height_;
  *mask = SkPath::Rect(gfx::RectFToSkRect(
      gfx::RectF((width() - w) / 2.0f, 0, w, h)));
  return true;
}

void NavigationDomainPillView::UpdatePagePointer(const gfx::Point& point) {
  // Native page surfaces may take over mouse tracking before a Views exit.
  if (point.y() >= y() + frame_height_ || !bounds().Contains(point)) {
    peek_timer_.Stop();
  }
  if (peeking_ && !bounds().Contains(point)) {
    Disengage();
    Rest();
  }
  if (peeking_ || engaged_ || HasBadgeFocus()) {
    return;
  }
  // Release farther out than we hide, so a stationary hand near the edge
  // never makes the badge flicker. A normal site stays tucked away.
  gfx::Rect zone = bounds();
  zone.Outset(clearing_page_ ? 30 : 14);
  const bool near = point.y() >= y() + frame_height_ && zone.Contains(point);
  if (near == clearing_page_) {
    return;
  }
  clearing_page_ = near;
  if (near) {
    Rest();
  } else if (identity_.security == NavigationPageIdentity::Security::kWarning) {
    ApplyMorph();
  }
}

void NavigationDomainPillView::OnMouseEntered(const ui::MouseEvent& event) {
  views::Button::OnMouseEntered(event);
  if (event.y() >= frame_height_) {
    return;
  }
  if (!has_badge()) {
    engaged_ = true;
    entered_callback_.Run();
    return;
  }
  peek_timer_.Start(FROM_HERE, kDomainPillPeekDelay, this,
                    &NavigationDomainPillView::PeekFromFrame);
}

void NavigationDomainPillView::PeekFromFrame() {
  if (!GetVisible() || navigation_visibility_ > 0.0 || !has_badge()) {
    return;
  }
  peeking_ = true;
  clearing_page_ = false;
  WakeUp();
}

void NavigationDomainPillView::Disengage() {
  peek_timer_.Stop();
  peeking_ = false;
  engaged_ = false;
}

void NavigationDomainPillView::OnMouseExited(const ui::MouseEvent& event) {
  views::Button::OnMouseExited(event);
  const bool close_peek = peeking_;
  Disengage();
  if (close_peek) {
    Rest();
  }
  exited_callback_.Run();
}

bool NavigationDomainPillView::HasBadgeFocus() const {
  return HasFocus() || copy_button_->HasFocus();
}

void NavigationDomainPillView::WakeUp() {
  if (clearing_page_ && !HasBadgeFocus()) {
    Rest();
    return;
  }
  idle_timer_.Stop();
  resting_ = false;
  if (reduced_motion_) {
    dim_animation_.Reset(0.0);
  } else {
    dim_animation_.SetSlideDuration(base::Milliseconds(140));
    dim_animation_.Hide();
  }
  ApplyMorph();
  if (!peeking_ && !HasBadgeFocus()) {
    idle_timer_.Start(FROM_HERE, kDomainPillIdleDelay, this,
                      &NavigationDomainPillView::Rest);
  }
}

void NavigationDomainPillView::Rest() {
  idle_timer_.Stop();
  if (HasBadgeFocus()) {
    return;
  }
  resting_ = true;
  if (reduced_motion_) {
    dim_animation_.Reset(1.0);
  } else {
    dim_animation_.SetSlideDuration(clearing_page_ ? base::Milliseconds(100)
                                                  : kDomainPillDimDuration);
    dim_animation_.Show();
  }
  ApplyMorph();
}

float NavigationDomainPillView::dim_factor() const {
  if (HasBadgeFocus()) {
    return 1.0f;
  }
  // Extension IDs and internal hosts are available on demand. Showing
  // a raw ID on every dashboard visit would cover the page's own tabs.
  if (!identity_.web_page &&
      identity_.security == NavigationPageIdentity::Security::kNone &&
      !peeking_) {
    return 0.0f;
  }
  const bool warning =
      identity_.security == NavigationPageIdentity::Security::kWarning;
  const float minimum = warning && !clearing_page_ ? kDomainPillRestingOpacity
                                                  : 0.0f;
  return 1.0f - (1.0f - minimum) *
                    static_cast<float>(dim_animation_.GetCurrentValue());
}

}  // namespace ahoi
