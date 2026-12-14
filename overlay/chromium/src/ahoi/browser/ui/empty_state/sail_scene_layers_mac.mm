// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/empty_state/sail_scene_layers_mac.h"

#import <QuartzCore/QuartzCore.h>

#include <algorithm>

#include "base/apple/foundation_util.h"

#import "ahoi/browser/ui/empty_state/sail_scene_build_mac.h"
#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#import "ahoi/browser/ui/empty_state/sail_scene_raster_mac.h"

namespace sail = ahoi::empty_state::sail;

namespace {

// Only a start from rest fades in: several tracks (glow breathing, glints,
// stars) do not stand at their still-image values at time 0. Returning to a
// paused scene continues it without a fade (#94, 22 Nov).
constexpr CFTimeInterval kFadeInDuration = 0.6;
// Back from a pause hidden on screen: the still image gives way to the held
// pose without a jump.
constexpr CFTimeInterval kFadeBackDuration = 0.25;
constexpr CFTimeInterval kGlideDuration = 0.4;

CALayer* Group() {
  CALayer* layer = [CALayer layer];
  layer.allowsGroupOpacity = NO;
  return layer;
}

}  // namespace

@implementation AhoiSailSceneView {
  CGSize _sourceSize;
  CGRect _drawingFrame;
  sail::SailCut _cut;
  bool _hasCut;
  CGColorRef _surface;
  sail::Rgb _ink;
  bool _hasColors;
  bool _dark;
  // Top-left coordinates for the scene. AppKit manages geometryFlipped of
  // the view's own layer, so the flip lives on this sublayer.
  CALayer* _stage;
  // The sunset or night sky over the whole scene, behind the drawing.
  CAGradientLayer* _sky;
  CALayer* _drawing;
  NSMutableArray<AhoiSailTrack*>* _tracks;
  NSUInteger _generation;
  BOOL _motionRunning;
  // The tracks are on their layers (paused or running). They began at
  // _trackBegin in the root layer's time, which a pause holds still, so the
  // scene runs on from where it stopped.
  BOOL _tracksAdded;
  CFTimeInterval _trackBegin;
  // A glide to rest is under way; asking again leaves it be.
  BOOL _gliding;
  // The next start fades the held scene back in (pauseMotionHiding:fadeBack:).
  BOOL _fadeBack;
  float _preferredFrameRate;
  BOOL _cameraDrift;
}

@synthesize motionRunning = _motionRunning;

- (instancetype)initWithFrame:(NSRect)frame {
  if ((self = [super initWithFrame:frame])) {
    _preferredFrameRate = 30;
    _cameraDrift = YES;
    _tracks = [NSMutableArray array];
    CALayer* root = [CALayer layer];
    root.masksToBounds = YES;
    _stage = [CALayer layer];
    _stage.geometryFlipped = YES;
    // The stage takes the view's size here and in -setFrameSize:. No
    // autoresizing: the root starts empty, so it would add the whole view
    // size a second time.
    _stage.anchorPoint = CGPointZero;
    _stage.frame = CGRectMake(0, 0, frame.size.width, frame.size.height);
    [root addSublayer:_stage];
    self.layer = root;
    self.wantsLayer = YES;
    self.hidden = YES;
  }
  return self;
}

- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  _stage.frame = CGRectMake(0, 0, size.width, size.height);
  [self placeSky];
  [CATransaction commit];
}

- (void)placeSky {
  sail::PlaceSky(_sky, sail::PaletteFor(_dark), _stage.bounds, _drawingFrame,
                 _sourceSize);
}

- (void)dealloc {
  CGColorRelease(_surface);
}

// Purely decorative: clicks and accessibility go to the browser below.
- (NSView*)hitTest:(NSPoint)point {
  return nil;
}

- (BOOL)isAccessibilityElement {
  return NO;
}

- (BOOL)accessibilityIsIgnored {
  return YES;
}

- (void)setDrawingMask:(NSData*)alpha size:(CGSize)size {
  const int width = static_cast<int>(size.width);
  const int height = static_cast<int>(size.height);
  if (width <= 0 || height <= 0 ||
      alpha.length < static_cast<NSUInteger>(width) * height) {
    return;
  }
  _sourceSize = size;
  _cut =
      sail::CutDrawing(base::apple::NSDataToSpan(alpha), width, height);
  _hasCut = true;
  [self rebuild];
}

- (void)setSurface:(CGColorRef)surface ink:(CGColorRef)ink dark:(BOOL)dark {
  // Retain first: `surface` may be the colour already held.
  CGColorRetain(surface);
  CGColorRelease(_surface);
  _surface = surface;
  _ink = sail::ToRgb(ink);
  _dark = dark;
  _hasColors = true;
  [self rebuild];
}

- (void)setFrameRate:(float)frameRate cameraDrift:(BOOL)cameraDrift {
  if (frameRate == _preferredFrameRate && cameraDrift == _cameraDrift) {
    return;
  }
  _preferredFrameRate = frameRate;
  _cameraDrift = cameraDrift;
  [self rebuild];
}

- (void)setDrawingFrame:(CGRect)frame {
  _drawingFrame = frame;
  if (!_drawing || _sourceSize.width <= 0 || _sourceSize.height <= 0) {
    return;
  }
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  _drawing.position = frame.origin;
  _drawing.transform =
      CATransform3DMakeScale(frame.size.width / _sourceSize.width,
                             frame.size.height / _sourceSize.height, 1);
  [self placeSky];
  [CATransaction commit];
}

- (void)setTopCornerRadius:(CGFloat)top bottomCornerRadius:(CGFloat)bottom {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  CALayer* root = self.layer;
  root.cornerRadius = std::max(top, bottom);
  root.cornerCurve = kCACornerCurveCircular;
  // The root's own corners are in AppKit's bottom-left space.
  CACornerMask mask = 0;
  if (top > 0) {
    mask |= kCALayerMinXMaxYCorner | kCALayerMaxXMaxYCorner;
  }
  if (bottom > 0) {
    mask |= kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner;
  }
  root.maskedCorners = mask;
  [CATransaction commit];
}

- (void)setCutouts:(NSArray<NSValue*>*)rects {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  CALayer* root = self.layer;
  if (rects.count == 0) {
    root.mask = nil;
  } else {
    // Even-odd: the view's bounds are filled, each cutout is a hole.
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathAddRect(path, nullptr, root.bounds);
    for (NSValue* value in rects) {
      CGPathAddRect(path, nullptr, NSRectToCGRect(value.rectValue));
    }
    CAShapeLayer* shape = [CAShapeLayer layer];
    shape.frame = root.bounds;
    shape.fillRule = kCAFillRuleEvenOdd;
    shape.path = path;
    CGPathRelease(path);
    root.mask = shape;
  }
  [CATransaction commit];
}

#pragma mark - Building

- (void)rebuild {
  if (!_hasCut || !_hasColors) {
    return;
  }
  // The new tracks take over the scene's time. A scene gliding to rest has
  // given its tracks up: it ends at rest, and its glide's completion is void.
  const BOOL hadTracks = _tracksAdded && !_gliding;
  const CFTimeInterval sceneTime =
      hadTracks ? [self localNow] - _trackBegin : 0;
  if (_gliding) {
    ++_generation;
    self.hidden = YES;
  }
  [self removeMotion];
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  self.layer.backgroundColor = _surface;
  [_sky removeFromSuperlayer];
  [_drawing removeFromSuperlayer];
  [_tracks removeAllObjects];
  _sky = sail::CreateSkyLayer(sail::PaletteFor(_dark));
  [_stage addSublayer:_sky];
  _drawing = Group();
  _drawing.anchorPoint = CGPointZero;
  _drawing.bounds = CGRectMake(0, 0, _sourceSize.width, _sourceSize.height);
  [_stage addSublayer:_drawing];

  [_tracks addObjectsFromArray:sail::BuildScene(
                                   _drawing, _cut,
                                   {.source_size = _sourceSize,
                                    .surface = sail::ToRgb(_surface),
                                    .surface_alpha = static_cast<float>(
                                        CGColorGetAlpha(_surface)),
                                    .ink = _ink,
                                    .dark = _dark,
                                    .camera_drift = _cameraDrift == YES})];
  if (hadTracks) {
    [self addTracksAtSceneTime:sceneTime];
  }
  [CATransaction commit];
  [self setDrawingFrame:_drawingFrame];
}

#pragma mark - Motion

- (void)applyFrameRate:(CAAnimation*)animation {
  const float rate = std::max(1.0f, _preferredFrameRate);
  animation.preferredFrameRateRange =
      CAFrameRateRangeMake(std::min(rate, 24.0f), rate, rate);
}

// The root layer's own time: it stands still while the scene is paused.
- (CFTimeInterval)localNow {
  return [self.layer convertTime:CACurrentMediaTime() fromLayer:nil];
}

- (void)addTracksAtSceneTime:(CFTimeInterval)sceneTime {
  // One shared begin, so every track agrees on the scene's time.
  _trackBegin = [self localNow] - sceneTime;
  for (AhoiSailTrack* track in _tracks) {
    [track.layer removeAnimationForKey:@"ahoi.glide"];
    CAKeyframeAnimation* animation = [track.animation copy];
    animation.beginTime = _trackBegin;
    [self applyFrameRate:animation];
    [track.layer addAnimation:animation forKey:track.key];
  }
  _tracksAdded = YES;
}

// Core Animation's pause: the root's time stops, and with it every track.
- (void)holdClock {
  CALayer* root = self.layer;
  if (root.speed == 0) {
    return;
  }
  const CFTimeInterval now = [self localNow];
  root.speed = 0;
  root.timeOffset = now;
}

- (void)releaseClock {
  CALayer* root = self.layer;
  if (root.speed != 0) {
    return;
  }
  const CFTimeInterval paused = root.timeOffset;
  root.speed = 1;
  root.timeOffset = 0;
  root.beginTime = 0;
  root.beginTime = [self localNow] - paused;
}

- (void)startMotion {
  if (_motionRunning || !_drawing) {
    return;
  }
  _motionRunning = YES;
  ++_generation;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [self releaseClock];
  if (_gliding) {
    // A glide to rest has given the tracks up; start over from rest.
    [self removeMotion];
  }
  const BOOL fromRest = !_tracksAdded;
  if (fromRest) {
    // From rest: the scene fades in over the still image below.
    [self addTracksAtSceneTime:0];
  }
  if (fromRest || (_fadeBack && self.hidden)) {
    CABasicAnimation* fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
    fade.fromValue = @0;
    fade.toValue = @1;
    fade.duration = fromRest ? kFadeInDuration : kFadeBackDuration;
    [self applyFrameRate:fade];
    [self.layer addAnimation:fade forKey:@"ahoi.fade"];
  }
  _fadeBack = NO;
  self.hidden = NO;
  [CATransaction commit];
}

- (void)pauseMotionHiding:(BOOL)hide fadeBack:(BOOL)fadeBack {
  if (hide && !self.hidden) {
    _fadeBack = fadeBack;
  }
  if (!_motionRunning) {
    if (hide) {
      self.hidden = YES;
    }
    return;
  }
  _motionRunning = NO;
  ++_generation;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [self holdClock];
  if (hide) {
    self.hidden = YES;
  }
  [CATransaction commit];
}

- (void)stopMotionGliding:(BOOL)glide {
  if (!_tracksAdded) {
    _motionRunning = NO;
    self.hidden = YES;
    return;
  }
  if (_gliding && glide) {
    return;
  }
  _motionRunning = NO;
  const NSUInteger generation = ++_generation;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  if (!glide || self.hidden) {
    [self removeMotion];
    self.hidden = YES;
    [CATransaction commit];
    return;
  }
  // A paused scene glides from where it stands.
  [self releaseClock];
  _gliding = YES;
  __weak AhoiSailSceneView* weakSelf = self;
  [CATransaction setCompletionBlock:^{
    AhoiSailSceneView* strongSelf = weakSelf;
    if (strongSelf && strongSelf->_generation == generation) {
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      [strongSelf removeMotion];
      // At rest the scene equals the still image below it.
      strongSelf.hidden = YES;
      [CATransaction commit];
    }
  }];
  // Glide every gliding track from where it is now back to its rest value;
  // the others keep running until the scene hides.
  for (AhoiSailTrack* track in _tracks) {
    if (!track.glides) {
      continue;
    }
    NSString* keyPath = track.animation.keyPath;
    id current = [track.layer.presentationLayer valueForKeyPath:keyPath];
    id rest = [track.layer valueForKeyPath:keyPath];
    [track.layer removeAnimationForKey:track.key];
    CABasicAnimation* back = [CABasicAnimation animationWithKeyPath:keyPath];
    back.additive = track.animation.additive;
    if (back.additive) {
      back.fromValue = @([current doubleValue] - [rest doubleValue]);
      back.toValue = @0;
    } else {
      back.fromValue = current;
      back.toValue = rest;
    }
    back.duration = kGlideDuration;
    back.timingFunction =
        [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    [self applyFrameRate:back];
    [track.layer addAnimation:back forKey:@"ahoi.glide"];
  }
  [CATransaction commit];
}

// The tracks leave; the next start begins at time 0. A held clock stays held
// (a rebuild while paused adds the new tracks at the paused time).
- (void)removeMotion {
  [self.layer removeAnimationForKey:@"ahoi.fade"];
  _gliding = NO;
  for (AhoiSailTrack* track in _tracks) {
    [track.layer removeAnimationForKey:track.key];
    [track.layer removeAnimationForKey:@"ahoi.glide"];
  }
  _tracksAdded = NO;
}

@end
