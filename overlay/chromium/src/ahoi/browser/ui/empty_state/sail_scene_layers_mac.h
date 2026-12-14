// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_LAYERS_MAC_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_LAYERS_MAC_H_

#import <AppKit/AppKit.h>

// The moving sail scene of the empty window (design D, "Mischung") as a Core
// Animation layer tree. Every animation is a repeating CAAnimation, so the
// motion runs in the render server: the app does no work per frame. The
// drawn water lines move themselves in a swell with a cross sea, the boat
// rides it, heels in the gusts and throws spray at the bow, its sails belly
// and flutter; the moon (dark) or the low sunset sun (light) shines with glow
// and halo over its sky and its light flashes on the drawn lines; gulls,
// glitter and, at night, stars and shooting stars join in. The
// view depends on AppKit and Core Animation only, so a measurement harness
// can host it unchanged. Scene values: sail_scene_geometry.h.
@interface AhoiSailSceneView : NSView

// Display rate requested for every animation, in frames per second, and
// whether the camera drifts over the drawing (BackgroundMotion, #120). A
// change rebuilds the scene at its current time.
- (void)setFrameRate:(float)frameRate cameraDrift:(BOOL)cameraDrift;

@property(nonatomic, readonly) BOOL motionRunning;

// The drawing's alpha, one byte per pixel, row by row.
- (void)setDrawingMask:(NSData*)alpha size:(CGSize)size;

// Colours: the surface below the drawing and the drawing's ink. `dark`
// selects the night (moon, stars) or the sunset (sun, warm sky).
- (void)setSurface:(CGColorRef)surface ink:(CGColorRef)ink dark:(BOOL)dark;

// Where the whole drawing lands, in the view's top-left coordinates.
- (void)setDrawingFrame:(CGRect)frame;

// Clips the scene like the content card: radius for the top corners and the
// bottom corners.
- (void)setTopCornerRadius:(CGFloat)top bottomCornerRadius:(CGFloat)bottom;
// Rects in view coordinates (bottom-left origin) that the scene leaves out,
// so what Views draws below shows there. An empty array removes the mask.
- (void)setCutouts:(NSArray<NSValue*>*)rects;

// Shows the scene and runs its motion: on from where a pause held it, or
// from rest, fading in over the still image below, the first time and after
// a stop. After a pause it continues where it stood, without a fade (#94).
- (void)startMotion;

// Holds the motion where it is; scene time and state continue on the next
// start. `hide` takes the scene off screen (a tab covers the empty state,
// or an own panel's scrim is in front). With `fadeBack` the next start
// fades the held scene in over the still image, which was on screen
// meanwhile and differs from the held pose.
- (void)pauseMotionHiding:(BOOL)hide fadeBack:(BOOL)fadeBack;

// Ends the motion at rest. With `glide` the layers ease back to rest first;
// the view then hides, leaving the identical still image painted below it.
- (void)stopMotionGliding:(BOOL)glide;

@end

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_LAYERS_MAC_H_
