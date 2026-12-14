// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media/auto_pip_window_cover.h"

namespace ahoi::window_cover {

BASE_FEATURE(kAhoiOtherAppCoverOcclusion, base::FEATURE_ENABLED_BY_DEFAULT);

namespace {

// Quartz's layer for ordinary document and app windows
// (kCGNormalWindowLevel).
constexpr int kNormalWindowLayer = 0;

}  // namespace

bool Contains(const Rect& outer, const Rect& inner) {
  if (inner.width <= 0 || inner.height <= 0) {
    return false;
  }
  return outer.x <= inner.x && outer.y <= inner.y &&
         outer.x + outer.width >= inner.x + inner.width &&
         outer.y + outer.height >= inner.y + inner.height;
}

bool IsCoveredByFrontmostApp(const std::vector<WindowInfo>& windows_above,
                             const Rect& browser_bounds,
                             int own_pid,
                             int frontmost_pid) {
  if (frontmost_pid <= 0 || frontmost_pid == own_pid) {
    return false;
  }
  for (const WindowInfo& window : windows_above) {
    if (window.owner_pid != frontmost_pid ||
        window.layer != kNormalWindowLayer || window.alpha < 1.0) {
      continue;
    }
    if (Contains(window.bounds, browser_bounds)) {
      return true;
    }
  }
  return false;
}

}  // namespace ahoi::window_cover
