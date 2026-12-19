// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/tab_switch_animator.h"

#include "ahoi/browser/ui/visual_style.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/gfx/animation/animation.h"

namespace ahoi {

TabSwitchAnimator::TabSwitchAnimator() = default;

TabSwitchAnimator::~TabSwitchAnimator() {
  Cancel();
}

void TabSwitchAnimator::Start(ui::Layer* contents_layer, bool reduced_motion) {
  Cancel();
  if (!contents_layer || reduced_motion ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }

  const base::TimeTicks now = base::TimeTicks::Now();
  const bool rapid_cycling =
      !last_start_time_.is_null() &&
      (now - last_start_time_) < visual_style::kTabSwitchRapidCyclingThreshold;
  last_start_time_ = now;
  if (rapid_cycling) {
    base::WeakPtr<ui::Layer> guard = contents_layer->AsWeakPtr();
    contents_layer->GetAnimator()->StopAnimatingProperty(
        ui::LayerAnimationElement::OPACITY);
    if (guard) {
      guard->SetOpacity(1.0f);
    }
    return;
  }

  const base::TimeDelta duration = gfx::Animation::RichAnimationDuration(
      visual_style::kTabSwitchTransitionDuration);
  if (duration.is_zero()) {
    return;
  }

  contents_layer_ = contents_layer->AsWeakPtr();
  resting_opacity_ = contents_layer->GetTargetOpacity();
  contents_layer->GetAnimator()->StopAnimatingProperty(
      ui::LayerAnimationElement::OPACITY);
  if (!contents_layer_) {
    resting_opacity_ = 1.0f;
    return;
  }
  contents_layer->SetOpacity(visual_style::kTabSwitchInitialOpacity *
                             resting_opacity_);

  ui::ScopedLayerAnimationSettings settings(contents_layer->GetAnimator());
  settings.SetPreemptionStrategy(
      ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET);
  settings.SetTransitionDuration(duration);
  settings.SetTweenType(visual_style::kMotionEnterCurve);
  contents_layer->SetOpacity(resting_opacity_);
}

void TabSwitchAnimator::Cancel() {
  if (contents_layer_) {
    contents_layer_->GetAnimator()->StopAnimatingProperty(
        ui::LayerAnimationElement::OPACITY);
    if (contents_layer_) {
      contents_layer_->SetOpacity(resting_opacity_);
    }
  }
  contents_layer_.reset();
  resting_opacity_ = 1.0f;
}

bool TabSwitchAnimator::is_animating() const {
  return contents_layer_ &&
         contents_layer_->GetAnimator()->IsAnimatingProperty(
             ui::LayerAnimationElement::OPACITY);
}

}  // namespace ahoi
