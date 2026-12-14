// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_transition.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"

namespace ahoi::appearance {

namespace {

// A layer whose share of the painted colour is below half an 8-bit step is
// invisible; dropping it cannot be seen.
constexpr float kInvisibleContribution = 0.5f / 255.0f;
// Frozen layers kept for very quick switches through many Spaces. Beyond
// this the two lowest layers are composited into one, which paints the same
// picture, so even key-repeat switching never jumps.
constexpr size_t kMaxFrozenLayers = 8;

// The colour `theme` paints at `position` (0 at the top, 1 at the bottom),
// interpolated in sRGB between its stops as the painter does.
SkColor4f ColorAt(const themes::ResolvedSpaceTheme& theme, float position) {
  const std::vector<SkColor>& colors = theme.colors;
  const std::vector<float>& positions = theme.positions;
  if (colors.empty()) {
    return SkColors::kTransparent;
  }
  if (position <= positions.front()) {
    return SkColor4f::FromColor(colors.front());
  }
  for (size_t i = 1; i < colors.size(); ++i) {
    if (position <= positions[i]) {
      const float span = positions[i] - positions[i - 1];
      const float t = span > 0.0f ? (position - positions[i - 1]) / span : 1.0f;
      const SkColor4f from = SkColor4f::FromColor(colors[i - 1]);
      const SkColor4f to = SkColor4f::FromColor(colors[i]);
      return {from.fR + (to.fR - from.fR) * t, from.fG + (to.fG - from.fG) * t,
              from.fB + (to.fB - from.fB) * t, 1.0f};
    }
  }
  return SkColor4f::FromColor(colors.back());
}

// Composites `top` over `bottom` into one layer that paints the same picture
// over the plain surface. Both are piecewise linear in sRGB, so their blend
// is piecewise linear on the union of their stop positions and exact up to
// 8-bit rounding. Grain is weighted by each layer's share.
SpaceThemeFrozenLayer MergeLayers(const SpaceThemeFrozenLayer& bottom,
                                  const SpaceThemeFrozenLayer& top) {
  const float a0 = bottom.alpha;
  const float a1 = top.alpha;
  const float alpha = 1.0f - (1.0f - a0) * (1.0f - a1);
  std::vector<float> positions = bottom.theme.positions;
  positions.insert(positions.end(), top.theme.positions.begin(),
                   top.theme.positions.end());
  std::sort(positions.begin(), positions.end());
  positions.erase(std::unique(positions.begin(), positions.end()),
                  positions.end());
  themes::ResolvedSpaceTheme merged;
  merged.positions = positions;
  const float w0 = alpha > 0.0f ? a0 * (1.0f - a1) / alpha : 0.0f;
  const float w1 = alpha > 0.0f ? a1 / alpha : 0.0f;
  for (float position : positions) {
    const SkColor4f c0 = ColorAt(bottom.theme, position);
    const SkColor4f c1 = ColorAt(top.theme, position);
    merged.colors.push_back(SkColor4f{c0.fR * w0 + c1.fR * w1,
                                      c0.fG * w0 + c1.fG * w1,
                                      c0.fB * w0 + c1.fB * w1, 1.0f}
                                .toSkColor());
  }
  merged.grain_opacity =
      bottom.theme.grain_opacity * w0 + top.theme.grain_opacity * w1;
  return SpaceThemeFrozenLayer(std::move(merged), alpha);
}

// Rewrites back-to-front `alphas` so that the whole stack paints as if it
// were faded to `opacity` as one group over the plain surface. Each layer's
// share of the final colour, alpha_i * prod_{j>i}(1 - alpha_j), scales by
// `opacity`; solving top-down gives the new alphas exactly.
std::vector<float> FadeStack(const std::vector<float>& alphas, float opacity) {
  std::vector<float> shares(alphas.size());
  float above = 1.0f;
  for (size_t i = alphas.size(); i-- > 0;) {
    shares[i] = alphas[i] * above * opacity;
    above *= 1.0f - alphas[i];
  }
  std::vector<float> faded(alphas.size());
  float remaining = 1.0f;
  for (size_t i = alphas.size(); i-- > 0;) {
    faded[i] =
        remaining > 0.0f ? std::clamp(shares[i] / remaining, 0.0f, 1.0f) : 0.0f;
    remaining *= 1.0f - faded[i];
  }
  return faded;
}

// Copies `on_screen` into layers that keep painting the same picture while
// a newer crossfade runs on top, without the layers nothing can see.
std::vector<SpaceThemeFrozenLayer> FreezeLayers(
    const std::vector<SpaceThemeLayer>& on_screen) {
  std::vector<SpaceThemeFrozenLayer> frozen;
  for (const SpaceThemeLayer& layer : on_screen) {
    frozen.emplace_back(*layer.theme, layer.alpha);
  }
  // Nothing below a fully opaque layer shows.
  for (size_t i = frozen.size(); i-- > 0;) {
    if (frozen[i].alpha >= 1.0f) {
      frozen.erase(frozen.begin(),
                   frozen.begin() + static_cast<std::ptrdiff_t>(i));
      break;
    }
  }
  // Drop layers whose share of the colour is invisible, then merge the
  // lowest ones while the stack is too tall.
  float above = 1.0f;
  for (size_t i = frozen.size(); i-- > 0;) {
    const float share = frozen[i].alpha * above;
    above *= 1.0f - frozen[i].alpha;
    if (share < kInvisibleContribution) {
      frozen.erase(frozen.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
  while (frozen.size() > kMaxFrozenLayers) {
    frozen[1] = MergeLayers(frozen[0], frozen[1]);
    frozen.erase(frozen.begin());
  }
  return frozen;
}

}  // namespace

SpaceThemeFrozenLayer::SpaceThemeFrozenLayer(
    themes::ResolvedSpaceTheme frozen_theme,
    float frozen_alpha)
    : theme(std::move(frozen_theme)), alpha(frozen_alpha) {}
SpaceThemeFrozenLayer::SpaceThemeFrozenLayer(const SpaceThemeFrozenLayer&) =
    default;
SpaceThemeFrozenLayer& SpaceThemeFrozenLayer::operator=(
    const SpaceThemeFrozenLayer&) = default;
SpaceThemeFrozenLayer::SpaceThemeFrozenLayer(SpaceThemeFrozenLayer&&) = default;
SpaceThemeFrozenLayer& SpaceThemeFrozenLayer::operator=(
    SpaceThemeFrozenLayer&&) = default;
SpaceThemeFrozenLayer::~SpaceThemeFrozenLayer() = default;

std::vector<SpaceThemeLayer> ComputeSpaceThemeLayers(
    const std::vector<SpaceThemeFrozenLayer>& below,
    const std::optional<themes::ResolvedSpaceTheme>& target,
    double progress) {
  const float p = static_cast<float>(std::clamp(progress, 0.0, 1.0));
  std::vector<SpaceThemeLayer> layers;
  if (p < 1.0f) {
    std::vector<float> alphas;
    alphas.reserve(below.size());
    for (const SpaceThemeFrozenLayer& layer : below) {
      alphas.push_back(layer.alpha);
    }
    // Under an incoming gradient what was on screen stays as it was;
    // towards a plain Space it fades out as one group.
    if (!target.has_value()) {
      alphas = FadeStack(alphas, 1.0f - p);
    }
    for (size_t i = 0; i < below.size(); ++i) {
      if (alphas[i] > 0.0f) {
        layers.push_back({.theme = &below[i].theme, .alpha = alphas[i]});
      }
    }
  }
  if (target.has_value() && p > 0.0f) {
    layers.push_back({.theme = &*target, .alpha = p});
  }
  return layers;
}

SpaceThemeTransition::SpaceThemeTransition(Observer* observer)
    : observer_(observer) {
  CHECK(observer_);
  animation_.Reset(1.0);
}

SpaceThemeTransition::~SpaceThemeTransition() = default;

void SpaceThemeTransition::SetTarget(
    std::optional<themes::ResolvedSpaceTheme> target,
    bool animate) {
  if (!initialized_ || !animate ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    Reset(std::move(target));
    return;
  }
  if (target == target_) {
    return;
  }

  // Freeze exactly what is on screen as the new starting point.
  // Build the frozen stack before replacing `below_`: layers() points into
  // it, and its pointers must be gone before the old stack is freed.
  std::vector<SpaceThemeFrozenLayer> frozen = FreezeLayers(layers());
  below_ = std::move(frozen);
  target_ = std::move(target);

  resetting_animation_ = true;
  animation_.Reset(0.0);
  resetting_animation_ = false;
  animation_.SetSlideDuration(visual_style::kWorkspaceTransitionDuration);
  animation_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
  animation_.Show();
  NotifyObserver();
}

void SpaceThemeTransition::Reset(
    std::optional<themes::ResolvedSpaceTheme> target) {
  const bool changed =
      !initialized_ || target != target_ || animation_.is_animating();
  initialized_ = true;
  below_.clear();
  target_ = std::move(target);
  resetting_animation_ = true;
  animation_.Reset(1.0);
  resetting_animation_ = false;
  if (changed) {
    NotifyObserver();
  }
}

std::vector<SpaceThemeLayer> SpaceThemeTransition::layers() const {
  if (!animation_.is_animating()) {
    return ComputeSpaceThemeLayers({}, target_, 1.0);
  }
  return ComputeSpaceThemeLayers(below_, target_, animation_.GetCurrentValue());
}

void SpaceThemeTransition::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation == &animation_) {
    NotifyObserver();
  }
}

void SpaceThemeTransition::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &animation_) {
    below_.clear();
    NotifyObserver();
  }
}

void SpaceThemeTransition::AnimationCanceled(const gfx::Animation* animation) {
  if (resetting_animation_) {
    return;
  }
  AnimationEnded(animation);
}

void SpaceThemeTransition::NotifyObserver() {
  observer_->OnSpaceThemeTransitionUpdated();
}

}  // namespace ahoi::appearance
