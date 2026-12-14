// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/empty_state/sail_scene_builder_mac.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

#import "ahoi/browser/ui/empty_state/sail_scene_motion_mac.h"
#include "base/containers/span.h"

namespace sail = ahoi::empty_state::sail;

using sail::Events;
using sail::Group;
using sail::ImageLayer;
using sail::kEventRate;
using sail::PointValue;
using sail::Sampled;
using sail::ShapeLayer;
using sail::Window;

namespace {
constexpr int kSkyLoopSamples = 48;
constexpr int kSkyShootingStarCycles = 4;
}  // namespace

@implementation AhoiSailSceneBuilder (Sky)

- (void)buildStars {
  const sail::Palette& p = [self palette];
  if (p.star_alpha <= 0) {
    return;
  }
  CGColorRef fill = sail::CreateColor(p.light, 1);
  for (const sail::Star& star : sail::Stars()) {
    CGPathRef path = sail::CreateSparklePath(star.size);
    CAShapeLayer* layer = ShapeLayer(path, fill, nullptr, 0);
    CGPathRelease(path);
    layer.position = CGPointMake(star.x, star.y);
    const auto opacity = [&](double level) {
      return p.star_alpha * (0.25 + 0.75 * level);
    };
    const auto scale = [](double level) { return 0.6 + 0.4 * level; };
    layer.opacity = static_cast<float>(opacity(sail::kStarRestLevel));
    const double rest = scale(sail::kStarRestLevel);
    layer.transform = CATransform3DMakeScale(rest, rest, 1);
    const int samples = static_cast<int>(star.period * kEventRate);
    [self addTrack:layer
         animation:Sampled(@"opacity", star.period, samples,
                           [&](double t) {
                             return @(opacity(sail::StarLevel(star, t)));
                           })
            glides:YES];
    [self addTrack:layer
         animation:Sampled(@"transform.scale", star.period, samples,
                           [&](double t) {
                             return @(scale(sail::StarLevel(star, t)));
                           })
            glides:YES];
    [_drawing addSublayer:layer];
  }
  CGColorRelease(fill);
}

- (void)buildGulls {
  const sail::Palette& p = [self palette];
  CGColorRef ink = sail::CreateColor(_ink, 1);
  for (size_t i = 0; i < std::size(sail::kGulls); ++i) {
    const sail::Gull& gull = base::span(sail::kGulls)[i];
    CAShapeLayer* layer =
        ShapeLayer(nullptr, nullptr, ink, sail::kGullLineWidth);
    layer.fillColor = nil;
    layer.opacity = 0;
    [self addTrack:layer
         animation:Sampled(@"path", sail::kGullFlapCycle,
                           static_cast<int>(sail::kGullFlapCycle * kEventRate),
                           [&](double t) {
                             return (__bridge_transfer id)sail::CreateGullPath(
                                 gull.span, sail::GullLift(gull, i, t));
                           })
            glides:NO];
    // Across the sky: linear, back to the left edge out of sight.
    const double u0 = sail::Fraction(gull.offset / gull.period);
    const double wrap = std::clamp(1 - u0, 1e-3, 1 - 2e-3);
    CAKeyframeAnimation* across =
        [CAKeyframeAnimation animationWithKeyPath:@"transform.translation.x"];
    across.values = @[
      @(sail::GullX(gull, 0)), @(1774 + 120), @(-120), @(sail::GullX(gull, 0))
    ];
    across.keyTimes = @[ @0, @(wrap), @(wrap + 1e-3), @1 ];
    across.duration = gull.period;
    across.additive = YES;
    [self addTrack:layer animation:across glides:NO];
    CAKeyframeAnimation* bob =
        Sampled(@"transform.translation.y", gull.bob, kSkyLoopSamples,
                [&](double t) { return @(sail::GullY(gull, i, t)); });
    bob.additive = YES;
    [self addTrack:layer animation:bob glides:NO];
    CAKeyframeAnimation* bank =
        Sampled(@"transform.rotation.z", gull.bob, kSkyLoopSamples,
                [&](double t) { return @(sail::GullBank(gull, i, t)); });
    bank.additive = YES;
    [self addTrack:layer animation:bank glides:NO];
    // Fade at the edges of the drawing, for windows wider than it.
    [self addTrack:layer
         animation:Sampled(@"opacity", gull.period,
                           static_cast<int>(gull.period * 4),
                           [&](double t) {
                             const float x =
                                 static_cast<float>(sail::GullX(gull, t));
                             return @(p.drawing_alpha *
                                      sail::SmoothStep(x, -120, -60) *
                                      (1 - sail::SmoothStep(x, 1774 + 60,
                                                            1774 + 120)));
                           })
            glides:YES];
    [_drawing addSublayer:layer];
  }
  CGColorRelease(ink);
}

- (void)buildShootingStar {
  const sail::Palette& p = [self palette];
  // Only at night: the sunset sky stays clear (#94 F2).
  if (p.shooting_star_alpha <= 0) {
    return;
  }
  const sail::Rgb color = p.shooting_star_in_ink ? _ink : p.lit;
  const double loop = kSkyShootingStarCycles * sail::kShootingStarPeriod;
  std::vector<Window> windows;
  for (int c = 0; c < kSkyShootingStarCycles; ++c) {
    const double from =
        c * sail::kShootingStarPeriod + sail::kShootingStarDelay;
    windows.emplace_back(from + 1e-3,
                         from + sail::kShootingStarDuration - 1e-3);
  }
  CALayer* star = Group();
  star.opacity = 0;
  // The tail lies along the direction of flight and ends at the head.
  CALayer* rotor = Group();
  rotor.transform =
      CATransform3DMakeRotation(std::atan2(sail::kShootingStarDirection.y,
                                           sail::kShootingStarDirection.x),
                                0, 0, 1);
  const int length = static_cast<int>(sail::kShootingStarTail);
  sail::ColorImage image(0, -3, length, 6);
  image.Over(color, [&](float px, float py) {
    const float along = px / length;
    return along * std::clamp(1.5f - std::fabs(py), 0.0f, 1.0f);
  });
  CALayer* tail = ImageLayer(image.CreateContents(),
                             CGRectMake(0, 0, image.width, image.height), 1);
  tail.anchorPoint = CGPointMake(1, 0.5);
  tail.position = CGPointZero;
  [self addTrack:tail
       animation:Events(@"transform.scale.x", loop, windows, nil,
                        [](double t) {
                          return @(std::max(1e-3, sail::ShootingStarAt(t).tail /
                                                      sail::kShootingStarTail));
                        })
          glides:NO];
  [rotor addSublayer:tail];
  [star addSublayer:rotor];
  CGColorRef fill = sail::CreateColor(color, 1);
  CGPathRef sparkle = sail::CreateSparklePath(7);
  [star addSublayer:ShapeLayer(sparkle, fill, nullptr, 0)];
  CGPathRelease(sparkle);
  CGColorRelease(fill);
  [self addTrack:star
       animation:Events(@"position", loop, windows, nil,
                        [](double t) {
                          return PointValue(sail::ShootingStarAt(t).head);
                        })
          glides:NO];
  [self addTrack:star
       animation:Events(@"opacity", loop, windows, @0,
                        [&](double t) {
                          return @(sail::ShootingStarAt(t).level *
                                   p.shooting_star_alpha);
                        })
          glides:YES];
  [_drawing addSublayer:star];
}

@end
