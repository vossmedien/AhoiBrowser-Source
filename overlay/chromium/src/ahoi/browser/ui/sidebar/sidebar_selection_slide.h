// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SELECTION_SLIDE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SELECTION_SLIDE_H_

#include "ahoi/browser/ui/motion/motion_trace.h"
#include "base/memory/raw_ref.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view_tracker.h"

namespace gfx {
class Canvas;
}

namespace ahoi::sidebar {

// One animation per list. The rows keep their bounds, hit targets and AX state.
class SidebarSelectionSlide final : public views::AnimationDelegateViews {
 public:
  explicit SidebarSelectionSlide(views::View& list);
  ~SidebarSelectionSlide() override;
  void Move(views::View* previous, views::View* next, bool enabled);
  bool IsMovingTo(const views::View* row) const;
  bool is_moving() const { return slide_.is_animating(); }
  // The list was rebuilt during the slide: goes on to the row that now shows
  // the selected tab, or ends when that row is somewhere else.
  void ContinueOn(views::View* row);
  void Paint(gfx::Canvas* canvas);

 private:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;
  void Finish();

  const raw_ref<views::View> list_;
  views::ViewTracker target_;
  gfx::Rect start_;
  gfx::Rect current_;
  gfx::Rect end_;
  motion::CompositorTransitionTrace trace_;
  gfx::SlideAnimation slide_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SELECTION_SLIDE_H_
