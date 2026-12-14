// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_input.h"

#import <AppKit/AppKit.h>

#include <cmath>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/timer/timer.h"

namespace ahoi::pip {
namespace {

MagnifyPhase PhaseFor(NSEventPhase phase) {
  if (phase & NSEventPhaseBegan) {
    return MagnifyPhase::kBegan;
  }
  if (phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) {
    return MagnifyPhase::kEnded;
  }
  return MagnifyPhase::kChanged;
}

}  // namespace

bool IsPrimaryPointerButtonDown() {
  return (NSEvent.pressedMouseButtons & 1u) != 0;
}

struct WindowDragMonitor::Impl {
  Impl(SampleCallback sample_callback, base::RepeatingClosure release_callback)
      : on_sample(std::move(sample_callback)),
        on_release(std::move(release_callback)) {}

  ~Impl() {
    if (observer) {
      [NSNotificationCenter.defaultCenter removeObserver:observer];
    }
  }

  void Start() {
    if (timer.IsRunning()) {
      return;
    }
    // One reading of the button decides both the sample and the timer, so a
    // release between two readings cannot leave a drag without its release.
    if (!Poll()) {
      return;
    }
    timer.Start(FROM_HERE, base::Milliseconds(16),
                base::BindRepeating(base::IgnoreResult(&Impl::Poll),
                                    base::Unretained(this)));
  }

  // Returns false once the button is up; the release has then been reported.
  bool Poll() {
    if (!IsPrimaryPointerButtonDown()) {
      timer.Stop();
      on_release.Run();
      return false;
    }
    // Cocoa screen coordinates have y up from the bottom of the primary
    // screen; views uses y down from its top.
    const NSPoint location = NSEvent.mouseLocation;
    NSArray<NSScreen*>* screens = NSScreen.screens;
    const CGFloat top = screens.count ? NSMaxY(screens[0].frame) : 0;
    on_sample.Run(gfx::Point(static_cast<int>(std::lround(location.x)),
                             static_cast<int>(std::lround(top - location.y))),
                  base::TimeTicks::Now());
    return true;
  }

  SampleCallback on_sample;
  base::RepeatingClosure on_release;
  base::RepeatingTimer timer;
  id observer = nil;
};

WindowDragMonitor::WindowDragMonitor(gfx::NativeWindow window,
                                     SampleCallback on_sample,
                                     base::RepeatingClosure on_release)
    : impl_(std::make_unique<Impl>(std::move(on_sample),
                                   std::move(on_release))) {
  NSWindow* ns_window = window.GetNativeNSWindow();
  if (!ns_window || !impl_->on_sample || !impl_->on_release) {
    return;
  }
  // The block only runs while `impl_` is alive: its destructor removes the
  // observer before the memory goes away, on the same thread.
  Impl* impl = impl_.get();
  impl_->observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSWindowWillMoveNotification
                  object:ns_window
                   queue:nil
              usingBlock:^(NSNotification* notification) {
                impl->Start();
              }];
}

WindowDragMonitor::~WindowDragMonitor() = default;

struct MagnifyGestureMonitor::ObjCStorage {
  id monitor = nil;
};

MagnifyGestureMonitor::MagnifyGestureMonitor(gfx::NativeWindow window,
                                             Callback callback)
    : objc_storage_(std::make_unique<ObjCStorage>()) {
  NSWindow* ns_window = window.GetNativeNSWindow();
  if (!ns_window || !callback) {
    return;
  }
  __weak NSWindow* weak_window = ns_window;
  Callback block_callback = std::move(callback);
  objc_storage_->monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskMagnify
                                   handler:^NSEvent*(NSEvent* event) {
                                     NSWindow* target = weak_window;
                                     if (!target || event.window != target) {
                                       return event;
                                     }
                                     block_callback.Run(
                                         PhaseFor(event.phase),
                                         static_cast<float>(
                                             event.magnification));
                                     return nil;
                                   }];
}

MagnifyGestureMonitor::~MagnifyGestureMonitor() {
  if (objc_storage_ && objc_storage_->monitor) {
    [NSEvent removeMonitor:objc_storage_->monitor];
    objc_storage_->monitor = nil;
  }
}

}  // namespace ahoi::pip
