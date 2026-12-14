// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_AUTO_PIP_WINDOW_COVER_H_
#define AHOI_BROWSER_MEDIA_AUTO_PIP_WINDOW_COVER_H_

#include <vector>

#include "base/feature_list.h"

// Whether another app's window covers a browser window completely (#102, #64
// K4b). Patch 0263 asks this in Chromium's macOS occlusion checker
// (content/app_shim_remote_cocoa/web_contents_occlusion_checker_mac.mm).
//
// AppKit keeps reporting a browser window as visible while a sliver of it
// still shows, for example through the rounded corner of an app window that
// lies over it with only a small margin. Chromium's own manual check closes
// that gap only for the browser's windows, never for other apps' windows, so
// the page stayed visible and automatic picture-in-picture never opened on an
// app switch. Like that manual check, a single window must contain the whole
// browser window frame; corners are not modelled.
//
// Only a normal, fully opaque window of the frontmost app counts. That app is
// what the user switched to, while transparent overlays, floating panels,
// menus and system layers above the browser belong to other apps or other
// window layers and never hide a page.
//
// Limit: Quartz reports a window's alpha, not whether its content is
// see-through. A maximised terminal or Electron window with a transparent
// background in front of the browser therefore counts as a cover, and the page
// behind it stops rendering until the user returns. Turn the rule off with
// --disable-features=AhoiOtherAppCoverOcclusion.

namespace ahoi::window_cover {

// Emergency switch for the rule below; on by default.
BASE_DECLARE_FEATURE(kAhoiOtherAppCoverOcclusion);

// Screen rectangle in Quartz window coordinates (origin top left).
struct Rect {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
};

// One on-screen window above the browser window, as Quartz lists it.
struct WindowInfo {
  int owner_pid = 0;
  int layer = 0;
  double alpha = 1.0;
  Rect bounds;
};

// True when `outer` contains `inner` completely. An empty `inner` is never
// contained.
bool Contains(const Rect& outer, const Rect& inner);

// True when one window of `frontmost_pid` in `windows_above` covers
// `browser_bounds`. `own_pid` is the browser process: its windows are left to
// Chromium's own check, and nothing counts while the browser itself is the
// frontmost app.
bool IsCoveredByFrontmostApp(const std::vector<WindowInfo>& windows_above,
                             const Rect& browser_bounds,
                             int own_pid,
                             int frontmost_pid);

}  // namespace ahoi::window_cover

#endif  // AHOI_BROWSER_MEDIA_AUTO_PIP_WINDOW_COVER_H_
