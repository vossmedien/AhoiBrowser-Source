// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MOTION_MOTION_TOKENS_H_
#define AHOI_BROWSER_UI_MOTION_MOTION_TOKENS_H_

#include <array>
#include <cstddef>

#include "base/time/time.h"
#include "ui/gfx/animation/tween.h"

namespace ahoi::motion {

// Components use a role instead of carrying their own durations. This keeps
// the reduced-motion fallback deterministic at one boundary.
enum class Token {
  kQuick,
  kNormal,
  kEmphasized,
};

enum class Direction {
  kEnter,
  kExit,
};

inline constexpr base::TimeDelta kQuick = base::Milliseconds(120);
inline constexpr base::TimeDelta kNormal = base::Milliseconds(180);
inline constexpr base::TimeDelta kEmphasized = base::Milliseconds(240);
inline constexpr base::TimeDelta kReducedCrossFade = base::Milliseconds(120);

// Confirmed at Chromium 160.0.8195.19: these Tween values implement the
// cubic-bezier curves from the motion contract, rather than approximating
// them locally.
inline constexpr gfx::Tween::Type kEaseOut =
    gfx::Tween::ACCEL_20_DECEL_100;
inline constexpr gfx::Tween::Type kEaseIn = gfx::Tween::FAST_OUT_LINEAR_IN;

// Chromium's LayerAnimator accepts Tween::Type only. Views that receive a
// value on every frame may use this short sampled spring (240 ms, bounce 0.12
// in the product vocabulary); the samples cap overshoot at two percent.
inline constexpr std::array<double, 11> kSpringSamples = {
    0.0, 0.27, 0.61, 0.87, 1.00, 1.018, 1.013, 1.006, 1.001, 1.0, 1.0,
};

constexpr double SpringValue(double progress) {
  if (progress <= 0.0) {
    return kSpringSamples.front();
  }
  if (progress >= 1.0) {
    return kSpringSamples.back();
  }
  const double clamped = progress;
  const double scaled = clamped * (kSpringSamples.size() - 1);
  const std::size_t lower = static_cast<std::size_t>(scaled);
  const std::size_t upper = lower + 1;
  const double fraction = scaled - lower;
  return kSpringSamples[lower] +
         (kSpringSamples[upper] - kSpringSamples[lower]) * fraction;
}

constexpr base::TimeDelta Duration(Token token) {
  switch (token) {
    case Token::kQuick:
      return kQuick;
    case Token::kNormal:
      return kNormal;
    case Token::kEmphasized:
      return kEmphasized;
  }
}

// Exit is deliberately shorter than entry. It avoids making a frequently used
// control wait while retaining the same visual role.
constexpr base::TimeDelta Resolve(Token token,
                                  Direction direction,
                                  bool reduced_motion) {
  if (reduced_motion)
    return kReducedCrossFade;
  const base::TimeDelta duration = Duration(token);
  return direction == Direction::kExit ? duration * 3 / 4 : duration;
}

}  // namespace ahoi::motion

#endif  // AHOI_BROWSER_UI_MOTION_MOTION_TOKENS_H_
