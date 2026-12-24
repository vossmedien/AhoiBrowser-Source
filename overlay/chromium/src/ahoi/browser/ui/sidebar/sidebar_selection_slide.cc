// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"

#include <cstdlib>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/visual_style.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

SidebarSelectionSlide::SidebarSelectionSlide(views::View& list)
    : views::AnimationDelegateViews(&list), list_(list) {
  slide_.SetSlideDuration(motion::kNormal);
  slide_.SetTweenType(motion::kEaseOut);
}

SidebarSelectionSlide::~SidebarSelectionSlide() = default;

bool SidebarSelectionSlide::IsMovingTo(const views::View* row) const {
  return row && target_.view() == row && row->parent() == &*list_ &&
         row->GetVisible() && row->bounds() == end_;
}

void SidebarSelectionSlide::Move(views::View* previous,
                                 views::View* next,
                                 bool enabled) {
  if (enabled && IsMovingTo(next)) {
    return;
  }
  const gfx::Rect from = IsMovingTo(previous)
                             ? current_
                             : (previous ? previous->bounds() : gfx::Rect());
  Finish();
  if (!enabled || !previous || !next || previous == next ||
      previous->parent() != &*list_ || next->parent() != &*list_ ||
      !next->IsDrawn() || !previous->IsDrawn() || from.IsEmpty() ||
      from.size() != next->size() || from.x() != next->x() ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  // Never scroll the list to follow a selection or sweep across a long list.
  const gfx::Rect visible = list_->GetVisibleBounds();
  if (!visible.Contains(from) || !visible.Contains(next->bounds()) ||
      std::abs(next->y() - from.y()) > 4 * from.height()) {
    return;
  }
  start_ = current_ = from;
  end_ = next->bounds();
  target_.SetView(next);
  slide_.Reset();
  if (motion::IsTracing() && list_->GetWidget()) {
    trace_.Start(list_->GetWidget()->GetCompositor(), "sidebar-selection",
                 motion::Token::kNormal, motion::kNormal);
  }
  slide_.Show();
}

void SidebarSelectionSlide::ContinueOn(views::View* row) {
  if (!is_moving() || target_.view()) {
    return;
  }
  target_.SetView(row);
  if (!IsMovingTo(row)) {
    Finish();
  }
}

void SidebarSelectionSlide::Paint(gfx::Canvas* canvas) {
  if (!IsMovingTo(target_.view())) {
    return;
  }
  gfx::RectF bounds(current_);
  bounds.Inset(gfx::InsetsF::VH(
      appearance::GetSidebarDensityMetricsForView(&*list_).row_vertical_inset,
      visual_style::kSidebarTabRowHorizontalInset));
  appearance::PaintSidebarRowSurface(
      canvas, &*list_, bounds, visual_style::kSidebarTabCornerRadius,
      visual_style::kSelectedSurface, /*active_workspace_pill=*/true);
}

void SidebarSelectionSlide::AnimationProgressed(const gfx::Animation*) {
  if (!IsMovingTo(target_.view())) {
    Finish();
    return;
  }
  const gfx::Rect next = slide_.CurrentValueBetween(start_, end_);
  if (current_ != next) {
    list_->SchedulePaintInRect(gfx::UnionRects(current_, next));
    current_ = next;
  }
  motion::RecordFrame("sidebar-selection", motion::Token::kNormal,
                      motion::kNormal, slide_.GetCurrentValue());
}

void SidebarSelectionSlide::AnimationEnded(const gfx::Animation*) {
  Finish();
}

void SidebarSelectionSlide::Finish() {
  trace_.Stop();
  if (slide_.is_animating()) {
    slide_.Stop();
  }
  if (!current_.IsEmpty()) {
    list_->SchedulePaintInRect(current_);
    list_->SchedulePaintInRect(end_);
    current_ = gfx::Rect();
  }
  target_.SetView(nullptr);
}

}  // namespace ahoi::sidebar
