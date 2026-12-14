// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/empty_state/sail_scene_builder_mac.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#import "ahoi/browser/ui/empty_state/sail_scene_motion_mac.h"
#include "base/containers/span.h"

namespace sail = ahoi::empty_state::sail;

using sail::Events;
using sail::Frame;
using sail::Group;
using sail::ImageLayer;
using sail::kEventRate;
using sail::PointValue;
using sail::RideTransform;
using sail::SailTileTransform;
using sail::Sampled;
using sail::ShapeLayer;
using sail::TileTransform;
using sail::TransformValue;
using sail::Window;

namespace {

// Samples per period of a smooth loop (swell, rolling, breathing light);
// linear in between.
constexpr int kLoopSamples = 48;
// The glitter is drawn on four sheets per water tile that flash in turns;
// their periods divide kSpeckLoop, as does the wave of light.
constexpr std::array<double, 4> kSpeckSheetPeriods = {0.9, 1.2, 1.8, 2.4};
constexpr double kSpeckLoop = 7.2;
// Spray and shooting stars vary per cycle; these many cycles form a loop.
constexpr int kSplashCycles = 3;
constexpr int kDrops = 9;

}  // namespace
@implementation AhoiSailTrack
@synthesize layer = _layer, key = _key, animation = _animation;
@synthesize glides = _glides;
@end

@implementation AhoiSailSceneBuilder

- (instancetype)initWithDrawing:(CALayer*)drawing
                            cut:(const sail::SailCut&)cut
                          input:(const sail::SceneInput&)input {
  if ((self = [super init])) {
    _drawing = drawing;
    _cut = &cut;
    _sourceSize = input.source_size;
    _surface = input.surface;
    _surfaceAlpha = input.surface_alpha;
    _ink = input.ink;
    _dark = input.dark;
    _cameraDrift = input.camera_drift;
    _tracks = [NSMutableArray array];
  }
  return self;
}

- (NSArray<AhoiSailTrack*>*)build {
  [self buildCamera];
  [self buildBody];
  [self buildStars];
  [self buildDrawing];
  [self buildShootingStar];
  return _tracks;
}

- (const sail::Palette&)palette {
  return sail::PaletteFor(_dark);
}

- (void)addTrack:(CALayer*)layer
       animation:(CAKeyframeAnimation*)animation
          glides:(BOOL)glides {
  AhoiSailTrack* track = [[AhoiSailTrack alloc] init];
  track.layer = layer;
  track.key = [NSString stringWithFormat:@"ahoi.%lu", _tracks.count];
  animation.repeatCount = HUGE_VALF;
  animation.calculationMode = kCAAnimationLinear;
  track.animation = animation;
  track.glides = glides;
  [_tracks addObject:track];
}

// The camera drifts slowly over the whole drawing; two periods that do not
// meet, so the drift never repeats as a figure.
- (void)buildCamera {
  if (!_cameraDrift) {
    return;
  }
  const struct {
    NSString* key_path;
    double amount;
    double period;
  } axes[] = {
      {@"sublayerTransform.translation.x", sail::kCameraDriftX,
       sail::kCameraDriftXPeriod},
      {@"sublayerTransform.translation.y", sail::kCameraDriftY,
       sail::kCameraDriftYPeriod},
  };
  for (const auto& axis : axes) {
    const double amount = axis.amount;
    const double period = axis.period;
    [self addTrack:_drawing
         animation:Sampled(axis.key_path, period, kLoopSamples,
                           [amount, period](double t) {
                             return
                                 @(amount * std::sin(sail::kTau * t / period));
                           })
            glides:YES];
  }
}

// A container the size of the drawing, for transforms in source pixels.
- (CALayer*)groupAnchoredAt:(CGPoint)anchor {
  CALayer* group = Group();
  group.bounds = CGRectMake(0, 0, _sourceSize.width, _sourceSize.height);
  group.anchorPoint =
      CGPointMake(anchor.x / _sourceSize.width, anchor.y / _sourceSize.height);
  group.position = anchor;
  return group;
}

// The moon (night) or the low sun (sunset) with glow and halo. No rings and
// no edge line; the disc itself is sharp (sail_scene_body.h).
- (void)buildBody {
  const sail::Palette& p = [self palette];
  const sail::Point body = p.body_center;
  const auto breath = [](double t) {
    return @(1 - sail::kMoonBreath +
             sail::kMoonBreath *
                 std::sin(sail::kTau * t / sail::kMoonBreathPeriod));
  };
  CALayer* light = Group();
  // The moon has no halo (alpha 0); only the sunset sun keeps one.
  if (p.halo_alpha > 0) {
    [light addSublayer:sail::CreateGlowLayer({body, p.halo_radius,
                                              p.halo_radius, p.halo_alpha, 0},
                                             p.halo)];
  }
  [light addSublayer:sail::CreateGlowLayer({body, p.glow_radius, p.glow_radius,
                                            p.glow_alpha, sail::kMoonGlowCore},
                                           p.light)];
  [self addTrack:light
       animation:Sampled(@"opacity", sail::kMoonBreathPeriod, kLoopSamples,
                         breath)
          glides:YES];
  [_drawing addSublayer:light];
  [_drawing addSublayer:sail::CreateBodyLayer(body, p.body_radius, p.moon,
                                              p.disc_alpha, _dark)];

  // The path of light on the water shimmers.
  CALayer* path = Group();
  for (size_t i = 0; i < 2; ++i) {
    [path addSublayer:sail::CreateGlowLayer(sail::PathGlow(i, p.path_alpha),
                                            p.light)];
  }
  [self addTrack:path animation:[self shimmer] glides:YES];
  [_drawing addSublayer:path];
}

- (CAKeyframeAnimation*)shimmer {
  return Sampled(@"opacity", sail::kShimmerPeriod, kLoopSamples, [](double t) {
    return @(1 - sail::kShimmer +
             sail::kShimmer * std::sin(sail::kTau * t / sail::kShimmerPeriod));
  });
}

- (void)buildDrawing {
  const sail::Palette& p = [self palette];
  const float alpha = p.drawing_alpha;
  const auto part = [&](size_t index) {
    const sail::AlphaImage& image = _cut->parts[index];
    return ImageLayer(sail::CreateTintedContents(image, _ink),
                      Frame(image, CGPointZero), alpha);
  };
  [_drawing addSublayer:part(sail::kStillPart)];
  const struct {
    size_t part;
    double drift;
    double period;
  } clouds[] = {
      {sail::kCloudFarPart, sail::kCloudFarDrift, sail::kCloudFarPeriod},
      {sail::kCloudNearPart, sail::kCloudNearDrift, sail::kCloudNearPeriod}};
  for (const auto& cloud : clouds) {
    CALayer* layer = part(cloud.part);
    CAKeyframeAnimation* drift = Sampled(
        @"transform.translation.x", cloud.period, kLoopSamples, [&](double t) {
          return @(-cloud.drift * std::sin(sail::kTau * t / cloud.period));
        });
    drift.additive = YES;
    [self addTrack:layer animation:drift glides:YES];
    [_drawing addSublayer:layer];
  }
  [self buildWater];
  [self buildBoat];
  [self buildGulls];
}

- (void)buildWater {
  const sail::Palette& p = [self palette];
  const std::vector<sail::Speck> specks = sail::Specks();
  for (size_t n = 0; n < _cut->tiles.size(); ++n) {
    const sail::WaterTile& tile = _cut->tiles[n];
    const CGPoint origin = CGPointMake(tile.left, tile.top);
    CALayer* layer = Group();
    layer.anchorPoint = CGPointZero;
    layer.bounds =
        CGRectMake(0, 0, tile.right - tile.left, tile.bottom - tile.top);
    layer.position = origin;
    if (!tile.ink.empty()) {
      [layer addSublayer:ImageLayer(sail::CreateTintedContents(tile.ink, _ink),
                                    Frame(tile.ink, origin), p.drawing_alpha)];
    }
    // The same lines in the colour of the light under the moon's path.
    if (!tile.lit.empty()) {
      CALayer* lit = ImageLayer(sail::CreateTintedContents(tile.lit, p.lit),
                                Frame(tile.lit, origin), 1);
      [self addTrack:lit animation:[self shimmer] glides:YES];
      [layer addSublayer:lit];
    }
    [self addGlintsToTile:tile layer:layer];
    [self addSpecks:specks toTile:tile index:n layer:layer];
    if (!layer.sublayers.count) {
      continue;
    }
    [self addTrack:layer
         animation:Sampled(@"transform", sail::kSwellPeriod, kLoopSamples,
                           [&](double t) {
                             return TransformValue(TileTransform(tile, t));
                           })
            glides:YES];
    [_drawing addSublayer:layer];
  }

  // At rest every third speck stays, at half strength.
  std::vector<const sail::Speck*> rest;
  for (const sail::Speck& speck : specks) {
    if (speck.tone) {
      rest.push_back(&speck);
    }
  }
  CGRect frame;
  id contents =
      sail::CreateSpeckContents(rest, p, sail::kSpeckRestLevel, &frame);
  CALayer* still = ImageLayer(contents, frame, 1);
  CAKeyframeAnimation* hidden = [CAKeyframeAnimation animation];
  hidden.keyPath = @"opacity";
  hidden.values = @[ @0, @0 ];
  hidden.duration = 1;
  [self addTrack:still animation:hidden glides:YES];
  [_drawing addSublayer:still];
}

// Glints: stretches of the drawn lines that flash in the light with a soft
// spot and a narrow streak along the line. They ride their tile.
- (void)addGlintsToTile:(const sail::WaterTile&)tile layer:(CALayer*)layer {
  const sail::Palette& p = [self palette];
  const std::vector<uint8_t>& water = _cut->water;
  const int width = _cut->width;
  for (size_t i = 0; i < std::size(sail::kGlintSpots); ++i) {
    const sail::Glint glint = sail::GlintAt(i);
    const int gx = glint.spot.x, gy = glint.spot.y;
    if (gx < tile.left || gx >= tile.right || gy < tile.top ||
        gy >= tile.bottom) {
      continue;
    }
    sail::ColorImage spot(gx - 24, gy - 18, 49, 37);
    const sail::Glow piece{{static_cast<float>(gx), static_cast<float>(gy)},
                           glint.radius,
                           glint.radius * 0.8f,
                           1,
                           0.35f};
    spot.Over(p.lit, [&](float px, float py) {
      const int x = static_cast<int>(px), y = static_cast<int>(py);
      if (x < 0 || y < 0 || x >= width || y >= _cut->height) {
        return 0.0f;
      }
      return water[static_cast<size_t>(y) * width + x] / 255.0f *
             sail::GlowAlphaAt(piece, px, py);
    });
    spot.Over(p.light, [&](float px, float py) {
      return sail::GlowAlphaAt(
          {{static_cast<float>(gx), static_cast<float>(gy)}, 24, 16, 0.26f, 0},
          px, py);
    });
    CALayer* light =
        ImageLayer(spot.CreateContents(),
                   CGRectMake(spot.x - tile.left, spot.y - tile.top, spot.width,
                              spot.height),
                   0);
    sail::ColorImage streak(-34, -4, 68, 8);
    streak.Over(p.light, [](float px, float py) {
      return sail::GlowAlphaAt({{0, 0}, 34, 3.2f, 0.8f, 0.3f}, px, py);
    });
    CALayer* line =
        ImageLayer(streak.CreateContents(),
                   CGRectMake(0, 0, streak.width, streak.height), 0);
    line.position = CGPointMake(gx + 0.5 - tile.left, gy + 0.5 - tile.top);

    // Up within 14 % of the period, down within 42 %, dark for the rest.
    const auto flash = [&](NSString* keyPath, double low, double high) {
      CAKeyframeAnimation* a =
          [CAKeyframeAnimation animationWithKeyPath:keyPath];
      a.values = @[ @(low), @(high), @(low), @(low) ];
      a.keyTimes = @[
        @0, @(sail::kGlintRise), @(sail::kGlintRise + sail::kGlintFall), @1
      ];
      a.duration = glint.period;
      a.timeOffset = std::fmod(glint.offset, glint.period);
      return a;
    };
    [self addTrack:light animation:flash(@"opacity", 0, glint.peak) glides:YES];
    [self addTrack:line animation:flash(@"opacity", 0, glint.peak) glides:YES];
    line.transform = CATransform3DMakeScale(12.0 / 34, 1, 1);
    [self addTrack:line
         animation:flash(@"transform.scale.x", 12.0 / 34,
                         (12 + 22 * glint.peak) / 34)
            glides:NO];
    [layer addSublayer:light];
    [layer addSublayer:line];
  }
}

// Glitter in the cone below the moon on sheets that flash in turns, with a
// wave of light that runs towards the viewer.
- (void)addSpecks:(const std::vector<sail::Speck>&)specks
           toTile:(const sail::WaterTile&)tile
            index:(size_t)n
            layer:(CALayer*)layer {
  const sail::Palette& p = [self palette];
  const double u =
      std::clamp(((tile.top + tile.bottom) / 2.0 - 683) / 198, 0.0, 1.0);
  for (size_t k = 0; k < kSpeckSheetPeriods.size(); ++k) {
    std::vector<const sail::Speck*> sheet;
    for (size_t i = k; i < specks.size(); i += kSpeckSheetPeriods.size()) {
      const sail::Speck& s = specks[i];
      if (s.x >= tile.left && s.x < tile.right && s.y >= tile.top &&
          s.y < tile.bottom) {
        sheet.push_back(&s);
      }
    }
    if (sheet.empty()) {
      continue;
    }
    CGRect frame;
    id contents = sail::CreateSpeckContents(sheet, p, 1, &frame);
    CALayer* sheetLayer =
        ImageLayer(contents, CGRectOffset(frame, -tile.left, -tile.top), 0);
    const double period = kSpeckSheetPeriods[k];
    const double offset = period * sail::Hash(n * 7.0 + k + 400);
    [self addTrack:sheetLayer
         animation:Sampled(@"opacity", kSpeckLoop,
                           static_cast<int>(kSpeckLoop * kEventRate),
                           [&](double t) {
                             const double wave =
                                 0.5 +
                                 0.5 * std::sin(sail::kTau *
                                                (u * 2.6 -
                                                 t / sail::kSpeckWavePeriod));
                             return @(sail::Flash(
                                          sail::Fraction((t + offset) / period),
                                          0.25, 0.5) *
                                      (0.3 + 0.7 * wave));
                           })
            glides:YES];
    [layer addSublayer:sheetLayer];
  }
}

- (void)buildBoat {
  const sail::Palette& p = [self palette];
  const CGPoint pivot = CGPointMake(sail::kBoatPivot.x, sail::kBoatPivot.y);
  CALayer* drift = [self groupAnchoredAt:CGPointZero];
  CAKeyframeAnimation* sideways =
      Sampled(@"transform.translation.x", sail::kBoatDriftPeriod, kLoopSamples,
              [](double t) { return @(sail::BoatDrift(t)); });
  sideways.additive = YES;
  [self addTrack:drift animation:sideways glides:YES];
  [self buildSplashIn:drift];

  CALayer* ride = [self groupAnchoredAt:pivot];
  [self addTrack:ride
       animation:Sampled(
                     @"transform", sail::kSwellPeriod, kLoopSamples,
                     [](double t) { return TransformValue(RideTransform(t)); })
          glides:YES];
  CALayer* wind = [self groupAnchoredAt:pivot];
  CAKeyframeAnimation* roll =
      Sampled(@"transform.rotation.z", sail::kWindPeriod, kLoopSamples,
              [](double t) { return @(sail::WindRoll(t)); });
  roll.additive = YES;
  [self addTrack:wind animation:roll glides:YES];
  // Each gust heels the boat to leeward and lets it come back up.
  CALayer* heel = [self groupAnchoredAt:pivot];
  CAKeyframeAnimation* heeling =
      Sampled(@"transform.rotation.z", sail::kGustLoop,
              static_cast<int>(sail::kGustLoop * kEventRate / 2),
              [](double t) { return @(sail::HeelRoll(t)); });
  heeling.additive = YES;
  [self addTrack:heel animation:heeling glides:YES];

  // The hull hides the water lines behind it, in the colour of the sky there.
  CGPathRef hull =
      sail::CreatePolygonPath(sail::kHull);
  CGColorRef surface = sail::CreateColor(
      sail::SkyOverSurface(p, _surface, sail::kBoatRidePoint.y), _surfaceAlpha);
  [heel addSublayer:ShapeLayer(hull, surface, nullptr, 0)];
  CGColorRelease(surface);
  CGPathRelease(hull);
  const sail::AlphaImage& boat = _cut->parts[sail::kHullPart];
  [heel addSublayer:ImageLayer(sail::CreateTintedContents(boat, _ink),
                               Frame(boat, CGPointZero), p.drawing_alpha)];
  [self buildSailsIn:heel];
  [wind addSublayer:heel];
  [ride addSublayer:wind];
  [drift addSublayer:ride];
  [_drawing addSublayer:drift];
}

// The sails in tiles that the wind bends: belly in the gusts, a fluttering
// leech in the lulls (sail::SailDx). Every tile shares its corners with its
// neighbours, so the cloth never tears.
- (void)buildSailsIn:(CALayer*)parent {
  const sail::Palette& p = [self palette];
  const int samples = static_cast<int>(sail::kGustLoop * kEventRate);
  for (const sail::WaterTile& tile : _cut->sail_tiles) {
    const CGPoint origin = CGPointMake(tile.left, tile.top);
    CALayer* layer = Group();
    layer.anchorPoint = CGPointZero;
    layer.bounds =
        CGRectMake(0, 0, tile.right - tile.left, tile.bottom - tile.top);
    layer.position = origin;
    [layer addSublayer:ImageLayer(sail::CreateTintedContents(tile.ink, _ink),
                                  Frame(tile.ink, origin), p.drawing_alpha)];
    [self addTrack:layer
         animation:Sampled(@"transform", sail::kGustLoop, samples,
                           [&](double t) {
                             return TransformValue(SailTileTransform(tile, t));
                           })
            glides:YES];
    [parent addSublayer:layer];
  }
}

// Spray each time the bow comes down: two curls of foam that widen and fade,
// and drops on throwing curves. In the boat's drifting frame.
- (void)buildSplashIn:(CALayer*)drift {
  const sail::Palette& p = [self palette];
  const double loop = kSplashCycles * sail::kSwellPeriod;
  CGColorRef ink = sail::CreateColor(_ink, 1);
  std::vector<sail::Point> bows;
  for (int c = 0; c < kSplashCycles; ++c) {
    const double at = sail::kSplashAt + c * sail::kSwellPeriod;
    sail::Pose pose = sail::WavePose(at);
    pose.roll += sail::WindRoll(at);
    bows.push_back(sail::BoatPoint(pose, sail::kBoatBow));
  }
  for (int j = 0; j < 2; ++j) {
    std::vector<Window> windows;
    for (int c = 0; c < kSplashCycles; ++c) {
      const double from = sail::kSplashAt + c * sail::kSwellPeriod + 0.22 * j;
      windows.emplace_back(from, from + 1.5);
    }
    const auto cycleAt = [&](double t) {
      for (int c = kSplashCycles - 1; c > 0; --c) {
        if (t >= windows[c].first - 0.01) {
          return c;
        }
      }
      return 0;
    };
    CAShapeLayer* curl = ShapeLayer(nullptr, nullptr, ink, 1.5);
    curl.opacity = 0;
    [self addTrack:curl
         animation:Events(@"path", loop, windows, nil,
                          [&](double t) {
                            const int c = cycleAt(t);
                            const double k = std::clamp(
                                (t - windows[c].first) / 1.5, 0.0, 1.0);
                            CGPathRef local = sail::CreateCurlPath(j, k);
                            const CGAffineTransform at =
                                CGAffineTransformMakeTranslation(bows[c].x,
                                                                 bows[c].y);
                            CGPathRef path =
                                CGPathCreateCopyByTransformingPath(local, &at);
                            CGPathRelease(local);
                            return (__bridge_transfer id)path;
                          })
            glides:NO];
    [self
         addTrack:curl
        animation:Events(@"opacity", loop, windows, @0,
                         [&](double t) {
                           const double k = std::clamp(
                               (t - windows[cycleAt(t)].first) / 1.5, 0.0, 1.0);
                           return @(0.9 * (1 - k) * p.drawing_alpha);
                         })
           glides:YES];
    [drift addSublayer:curl];
  }
  for (int c = 0; c < kSplashCycles; ++c) {
    for (int j = 0; j < kDrops; ++j) {
      const double seed = c * 17 + j;
      const double start = sail::kSplashAt + c * sail::kSwellPeriod +
                           0.14 * sail::Hash(seed + 1);
      const double life = 0.7 + 0.5 * sail::Hash(seed + 2);
      const double vx = 26 + 120 * sail::Hash(seed + 3);
      const double vy = 70 + 125 * sail::Hash(seed + 4);
      const CGFloat r = 1.1 + 1.5 * sail::Hash(seed + 5);
      const sail::Point from = bows[c];
      CALayer* drop = [CALayer layer];
      drop.bounds = CGRectMake(0, 0, 2 * r, 2 * r);
      drop.cornerRadius = r;
      drop.backgroundColor = ink;
      drop.opacity = 0;
      const std::vector<Window> window = {{start, start + life}};
      [self addTrack:drop
           animation:Events(@"position", loop, window, nil,
                            [&](double t) {
                              const double a = t - start;
                              return PointValue(
                                  {static_cast<float>(from.x + 4 + vx * a),
                                   static_cast<float>(from.y - vy * a +
                                                      190 * a * a)});
                            })
              glides:NO];
      [self addTrack:drop
           animation:Events(@"opacity", loop, window, @0,
                            [&](double t) {
                              const double a = (t - start) / life;
                              return @((1 - a * a) * p.drawing_alpha);
                            })
              glides:YES];
      [drift addSublayer:drop];
    }
  }
  CGColorRelease(ink);
}
@end

namespace ahoi::empty_state::sail {

NSArray<AhoiSailTrack*>* BuildScene(CALayer* drawing,
                                    const SailCut& cut,
                                    const SceneInput& input) {
  return [[[AhoiSailSceneBuilder alloc] initWithDrawing:drawing
                                                    cut:cut
                                                  input:input] build];
}

}  // namespace ahoi::empty_state::sail
