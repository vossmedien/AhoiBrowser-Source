// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/sail_scene_host.h"

#import <AppKit/AppKit.h>

#include <cstdint>
#include <vector>

#include "base/apple/foundation_util.h"
#include "base/containers/span.h"
#import "ahoi/browser/ui/empty_state/sail_scene_layers_mac.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkRegion.h"

namespace ahoi::empty_state {
namespace {

CGColorRef CreateColor(SkColor color) {
  return CGColorCreateSRGB(
      SkColorGetR(color) / 255.0, SkColorGetG(color) / 255.0,
      SkColorGetB(color) / 255.0, SkColorGetA(color) / 255.0);
}

}  // namespace

struct SailSceneHost::State {
  __weak NSWindow* window = nil;
  AhoiSailSceneView* __strong view = nil;
  id __strong occlusion_observer = nil;
  bool has_mask = false;
  // The scene in the root view, for the cutouts.
  gfx::Rect bounds;
  // The cutouts last handed to the view, in its own coordinates, and the
  // view size its mask was built for.
  std::vector<gfx::Rect> cutouts;
  gfx::Size mask_size;
};

SailSceneHost::SailSceneHost(gfx::NativeWindow window,
                             base::RepeatingClosure occlusion_changed)
    : state_(std::make_unique<State>()) {
  state_->window = window.GetNativeNSWindow();
  state_->occlusion_observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSWindowDidChangeOcclusionStateNotification
                  object:state_->window
                   queue:NSOperationQueue.mainQueue
              usingBlock:^(NSNotification* notification) {
                occlusion_changed.Run();
              }];
  state_->view = [[AhoiSailSceneView alloc] initWithFrame:NSZeroRect];
  // Content views of Views windows are not flipped: keep the distance to the
  // window top while AppKit resizes the window ahead of the Views layout.
  state_->view.autoresizingMask = NSViewMinYMargin;
}

SailSceneHost::~SailSceneHost() {
  [NSNotificationCenter.defaultCenter
      removeObserver:state_->occlusion_observer];
  [state_->view stopMotionGliding:NO];
  [state_->view removeFromSuperview];
}

void SailSceneHost::SetDrawing(const SkBitmap& drawing,
                               SkColor surface,
                               SkColor ink,
                               bool dark) {
  if (drawing.colorType() != kN32_SkColorType || drawing.width() <= 0 ||
      drawing.height() <= 0) {
    return;
  }
  if (!state_->has_mask) {
    // The cut into parts and wave tiles runs once per host.
    NSMutableData* alpha =
        [NSMutableData dataWithLength:static_cast<NSUInteger>(drawing.width()) *
                                      drawing.height()];
    base::span<uint8_t> bytes = base::apple::NSMutableDataToSpan(alpha);
    for (int y = 0; y < drawing.height(); ++y) {
      for (int x = 0; x < drawing.width(); ++x) {
        bytes[static_cast<size_t>(y) * drawing.width() + x] =
            SkColorGetA(drawing.getColor(x, y));
      }
    }
    [state_->view setDrawingMask:alpha
                            size:CGSizeMake(drawing.width(), drawing.height())];
    state_->has_mask = true;
  }
  CGColorRef surface_color = CreateColor(surface);
  CGColorRef ink_color = CreateColor(ink);
  [state_->view setSurface:surface_color ink:ink_color dark:dark];
  CGColorRelease(surface_color);
  CGColorRelease(ink_color);
}

void SailSceneHost::SetBounds(const gfx::Rect& bounds,
                              const gfx::Rect& drawing_bounds,
                              float top_corner_radius,
                              float bottom_corner_radius) {
  NSView* content_view = state_->window.contentView;
  if (!content_view) {
    return;
  }
  AhoiSailSceneView* view = state_->view;
  if (view.superview != content_view) {
    [view removeFromSuperview];
    // On top of Chromium's compositor content of the window.
    [content_view addSubview:view];
  }
  state_->bounds = bounds;
  const CGFloat height = NSHeight(content_view.bounds);
  const NSRect frame = NSMakeRect(bounds.x(), height - bounds.bottom(),
                                  bounds.width(), bounds.height());
  if (!NSEqualRects(view.frame, frame)) {
    view.frame = frame;
  }
  [view setDrawingFrame:CGRectMake(drawing_bounds.x(), drawing_bounds.y(),
                                   drawing_bounds.width(),
                                   drawing_bounds.height())];
  [view setTopCornerRadius:top_corner_radius
        bottomCornerRadius:bottom_corner_radius];
}

void SailSceneHost::SetCutouts(const std::vector<gfx::Rect>& rects) {
  // The view is not flipped: its origin is at the bottom left. The union
  // splits into disjoint rects, so overlapping covers (pill and badge in a
  // narrow window) stay holes under the view's even-odd mask.
  const gfx::Rect& bounds = state_->bounds;
  SkRegion region;
  for (const gfx::Rect& rect : rects) {
    region.op(SkIRect::MakeXYWH(rect.x() - bounds.x(),
                                bounds.bottom() - rect.bottom(), rect.width(),
                                rect.height()),
              SkRegion::kUnion_Op);
  }
  std::vector<gfx::Rect> local;
  for (SkRegion::Iterator it(region); !it.done(); it.next()) {
    const SkIRect& r = it.rect();
    local.emplace_back(r.x(), r.y(), r.width(), r.height());
  }
  // Covers report often (every layout of the sidebar or navigation row);
  // the mask only changes with them and with the scene's size.
  if (local == state_->cutouts && bounds.size() == state_->mask_size) {
    return;
  }
  state_->cutouts = local;
  state_->mask_size = bounds.size();
  NSMutableArray<NSValue*>* values = [NSMutableArray array];
  for (const gfx::Rect& r : local) {
    [values addObject:[NSValue valueWithRect:NSMakeRect(r.x(), r.y(), r.width(),
                                                        r.height())]];
  }
  [state_->view setCutouts:values];
}

void SailSceneHost::SetMotionStyle(float frame_rate, bool camera_drift) {
  [state_->view setFrameRate:frame_rate cameraDrift:camera_drift];
}

void SailSceneHost::Start() {
  if (state_->view.superview) {
    [state_->view startMotion];
  }
}

void SailSceneHost::Pause(bool hide, bool fade_back) {
  [state_->view pauseMotionHiding:hide fadeBack:fade_back];
}

void SailSceneHost::Stop(bool glide) {
  [state_->view stopMotionGliding:glide];
}

bool SailSceneHost::IsRunning() const {
  return state_->view.motionRunning;
}

bool SailSceneHost::IsWindowOccluded() const {
  NSWindow* window = state_->window;
  return window && window.visible &&
         !(window.occlusionState & NSWindowOcclusionStateVisible);
}

}  // namespace ahoi::empty_state
