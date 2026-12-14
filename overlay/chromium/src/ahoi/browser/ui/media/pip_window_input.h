// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_INPUT_H_
#define AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_INPUT_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/native_ui_types.h"

// Platform input the floating video window needs beyond views events (Z6,
// #82): whether the user still holds the pointer button after a window drag
// paused, the pointer during a window drag, and the trackpad pinch over the
// window. views on macOS does not turn NSEvent magnify events into gesture
// events, so the monitor reads them for this one window only; every other
// window keeps AppKit's handling.

namespace ahoi::pip {

// True while the primary pointer button is held anywhere on screen.
bool IsPrimaryPointerButtonDown();

// Follows user drags of one window. On macOS the window server moves a window
// dragged by its background and reports the new frame only when the drag
// ends, so views sees no moves while the user drags. AppKit announces the
// drag (NSWindowWillMoveNotification); from then on the monitor samples the
// pointer about once a frame while the primary button is held and reports
// the release.
class WindowDragMonitor {
 public:
  // `pointer` is in screen coordinates with y pointing down.
  using SampleCallback =
      base::RepeatingCallback<void(const gfx::Point& pointer,
                                   base::TimeTicks now)>;

  // The callbacks run on the UI thread and never after destruction.
  WindowDragMonitor(gfx::NativeWindow window,
                    SampleCallback on_sample,
                    base::RepeatingClosure on_release);
  WindowDragMonitor(const WindowDragMonitor&) = delete;
  WindowDragMonitor& operator=(const WindowDragMonitor&) = delete;
  ~WindowDragMonitor();

 private:
#if BUILDFLAG(IS_MAC)
  struct Impl;
  std::unique_ptr<Impl> impl_;
#endif
};

enum class MagnifyPhase {
  kBegan,
  kChanged,
  kEnded,
};

class MagnifyGestureMonitor {
 public:
  // `magnification` is the change since the previous event, as reported by
  // the trackpad (0.1 means ten percent larger).
  using Callback =
      base::RepeatingCallback<void(MagnifyPhase phase, float magnification)>;

  // Reports pinch gestures over `window` until destroyed. The callback runs
  // synchronously on the UI thread and never after destruction.
  MagnifyGestureMonitor(gfx::NativeWindow window, Callback callback);
  MagnifyGestureMonitor(const MagnifyGestureMonitor&) = delete;
  MagnifyGestureMonitor& operator=(const MagnifyGestureMonitor&) = delete;
  ~MagnifyGestureMonitor();

 private:
#if BUILDFLAG(IS_MAC)
  struct ObjCStorage;
  std::unique_ptr<ObjCStorage> objc_storage_;
#endif
};

}  // namespace ahoi::pip

#endif  // AHOI_BROWSER_UI_MEDIA_PIP_WINDOW_INPUT_H_
