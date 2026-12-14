// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILDER_MAC_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILDER_MAC_H_

#import "ahoi/browser/ui/empty_state/sail_scene_build_mac.h"

#include "base/memory/raw_ptr.h"

// Internal builder shared by the scene's drawing and sky implementation files.
@interface AhoiSailSceneBuilder : NSObject {
 @private
  CALayer* _drawing;
  raw_ptr<const ahoi::empty_state::sail::SailCut> _cut;
  CGSize _sourceSize;
  ahoi::empty_state::sail::Rgb _surface;
  float _surfaceAlpha;
  ahoi::empty_state::sail::Rgb _ink;
  bool _dark;
  bool _cameraDrift;
  NSMutableArray<AhoiSailTrack*>* _tracks;
}
- (instancetype)initWithDrawing:(CALayer*)drawing
                            cut:(const ahoi::empty_state::sail::SailCut&)cut
                          input:(const ahoi::empty_state::sail::SceneInput&)input;
- (NSArray<AhoiSailTrack*>*)build;
- (const ahoi::empty_state::sail::Palette&)palette;
- (void)addTrack:(CALayer*)layer
       animation:(CAKeyframeAnimation*)animation
          glides:(BOOL)glides;
@end

@interface AhoiSailSceneBuilder (Sky)
- (void)buildStars;
- (void)buildGulls;
- (void)buildShootingStar;
@end

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_BUILDER_MAC_H_
