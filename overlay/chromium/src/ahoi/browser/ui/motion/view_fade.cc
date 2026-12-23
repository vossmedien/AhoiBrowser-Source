// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/motion/view_fade.h"

#include <memory>
#include <utility>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/transform_util.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"

namespace ahoi::motion {

void FadeIn(views::View* view, float start_scale) {
  ui::Layer* const layer = view->layer();
  CHECK(layer);
  const bool reduced = !gfx::Animation::ShouldRenderRichAnimation();
  if (!view->GetVisible()) {
    layer->GetAnimator()->AbortAllAnimations();
    layer->SetOpacity(0.0f);
    layer->SetTransform(
        reduced || start_scale == 1.0f
            ? gfx::Transform()
            : gfx::GetScaleTransform(view->GetLocalBounds().CenterPoint(),
                                     start_scale));
    view->SetVisible(true);
  } else if (layer->GetTargetOpacity() == 1.0f) {
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(Resolve(Token::kQuick, Direction::kEnter, reduced))
      .SetOpacity(layer, 1.0f, kEaseOut)
      .SetTransform(layer, gfx::Transform(), kEaseOut);
}

void FadeOut(views::View* view) {
  ui::Layer* const layer = view->layer();
  CHECK(layer);
  if (!view->GetVisible() || layer->GetTargetOpacity() == 0.0f) {
    return;
  }
  auto tracker = std::make_unique<views::ViewTracker>(view);
  views::AnimationBuilder()
      .OnEnded(base::BindOnce(
          [](std::unique_ptr<views::ViewTracker> tracker) {
            views::View* const faded = tracker->view();
            // A FadeIn() that took over has another target.
            if (faded && faded->layer() &&
                faded->layer()->GetTargetOpacity() == 0.0f) {
              faded->SetVisible(false);
              faded->layer()->SetOpacity(1.0f);
            }
          },
          std::move(tracker)))
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(Resolve(Token::kQuick, Direction::kExit,
                           !gfx::Animation::ShouldRenderRichAnimation()))
      .SetOpacity(layer, 0.0f, kEaseIn);
}

}  // namespace ahoi::motion
