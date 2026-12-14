// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_input.h"

// Ahoi ships on macOS only. Elsewhere the floating window keeps Chromium's
// behavior: no pinch, and every move counts as a browser move.

namespace ahoi::pip {

bool IsPrimaryPointerButtonDown() {
  return false;
}

WindowDragMonitor::WindowDragMonitor(gfx::NativeWindow window,
                                     SampleCallback on_sample,
                                     base::RepeatingClosure on_release) {}

WindowDragMonitor::~WindowDragMonitor() = default;

MagnifyGestureMonitor::MagnifyGestureMonitor(gfx::NativeWindow window,
                                             Callback callback) {}

MagnifyGestureMonitor::~MagnifyGestureMonitor() = default;

}  // namespace ahoi::pip
