// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILD_MAC_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILD_MAC_H_

#import <QuartzCore/QuartzCore.h>

#import "ahoi/browser/ui/empty_state/sail_scene_raster_mac.h"

// One looping animation of the sail scene, so a stop can glide it back to
// its rest value.
@interface AhoiSailTrack : NSObject
@property(nonatomic, strong) CALayer* layer;
@property(nonatomic, copy) NSString* key;
@property(nonatomic, strong) CAKeyframeAnimation* animation;
// NO: keeps running while the scene glides to rest (shapes and paths of
// decorations that fade out through their own opacity track).
@property(nonatomic) BOOL glides;
@end

namespace ahoi::empty_state::sail {

// Plain values only: the cut is passed by reference to BuildScene.
struct SceneInput {
  CGSize source_size = CGSizeZero;
  Rgb surface{0, 0, 0};
  float surface_alpha = 1;
  Rgb ink{0, 0, 0};
  bool dark = true;
  // The camera drifts over the drawing (BackgroundMotion, #120).
  bool camera_drift = true;
};

// Builds scene D at rest into `drawing` (a container in drawing pixels) and
// returns its looping tracks, not yet added to their layers. Back to front
// as in segel.js: moon and sky, the drawing with its light, the shooting
// star.
NSArray<AhoiSailTrack*>* BuildScene(CALayer* drawing,
                                    const SailCut& cut,
                                    const SceneInput& input);

}  // namespace ahoi::empty_state::sail

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILD_MAC_H_
