// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_MOTION_MAC_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_MOTION_MAC_H_

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#import "ahoi/browser/ui/empty_state/sail_scene_raster_mac.h"

// The Core Animation building blocks of the sail scene: sampled loops,
// event windows, plain layers and the swell's and wind's tile transforms.
namespace ahoi::empty_state::sail {

// Samples per second for shapes and short events (wings, spray, stars).
constexpr double kEventRate = 30;

using Window = std::pair<double, double>;

NSValue* TransformValue(const CATransform3D& transform);

NSValue* PointValue(Point point);

// A looping keyframe animation of `value(t)` over `duration`, t from 0.
template <typename Value>
CAKeyframeAnimation* Sampled(NSString* keyPath,
                             double duration,
                             int samples,
                             Value value) {
  NSMutableArray* values = [NSMutableArray arrayWithCapacity:samples + 1];
  for (int i = 0; i <= samples; ++i) {
    [values addObject:value(duration * i / samples)];
  }
  CAKeyframeAnimation* animation =
      [CAKeyframeAnimation animationWithKeyPath:keyPath];
  animation.values = values;
  animation.duration = duration;
  return animation;
}

// A loop that is busy only inside `windows` (sampled at kEventRate). Outside
// them it shows `outside`, or, if nil, holds the nearest value of a window.
template <typename Value>
CAKeyframeAnimation* Events(NSString* keyPath,
                            double duration,
                            const std::vector<Window>& windows,
                            id outside,
                            Value value) {
  NSMutableArray* values = [NSMutableArray array];
  NSMutableArray* times = [NSMutableArray array];
  const auto add = [&](double t, id v) {
    t = std::clamp(t, 0.0, duration);
    if (times.count && t < [times.lastObject doubleValue]) {
      t = [times.lastObject doubleValue];
    }
    [times addObject:@(t)];
    [values addObject:v];
  };
  add(0, outside ?: value(windows.front().first));
  for (const auto& [from, to] : windows) {
    if (outside) {
      add(from - 1e-3, outside);
    }
    const int steps = std::max(2, static_cast<int>((to - from) * kEventRate));
    for (int i = 0; i <= steps; ++i) {
      add(from + (to - from) * i / steps,
          value(from + (to - from) * i / steps));
    }
    if (outside) {
      add(to + 1e-3, outside);
    }
  }
  add(duration, outside ?: value(windows.front().first));
  for (NSUInteger i = 0; i < times.count; ++i) {
    times[i] = @([times[i] doubleValue] / duration);
  }
  CAKeyframeAnimation* animation =
      [CAKeyframeAnimation animationWithKeyPath:keyPath];
  animation.values = values;
  animation.keyTimes = times;
  animation.duration = duration;
  return animation;
}

// A layer without contents that only groups and moves its sublayers. Its
// opacity applies to every sublayer alone, so it never renders offscreen.
CALayer* Group();
CALayer* ImageLayer(id contents, CGRect frame, float opacity);
CGRect Frame(const AlphaImage& image, CGPoint origin);
CAShapeLayer* ShapeLayer(CGPathRef path,
                         CGColorRef fill,
                         CGColorRef stroke,
                         CGFloat width);
// The quad the swell makes of a water tile at `t`, as the tile's transform.
CATransform3D TileTransform(const WaterTile& tile, double t);
// The quad the wind makes of a sail tile at `t`, as the tile's transform.
CATransform3D SailTileTransform(const WaterTile& tile, double t);
// The boat's heave and lean on the swell about its pivot.
CATransform3D RideTransform(double t);

}  // namespace ahoi::empty_state::sail

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_MOTION_MAC_H_
