// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_DIAGNOSTICS_H_
#define AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_DIAGNOSTICS_H_

#include <string>
#include <string_view>

#include "ahoi/browser/ui/shell/navigation_surface_state.h"

namespace ahoi {

// Stable, privacy-neutral name of a navigation surface lease.
std::string_view NavigationSurfaceReasonName(
    NavigationSurfaceState::Reason reason);

// Appends one line to ~/Library/Logs/AhoiBrowser/navigation-surface.log on a
// best-effort background task. Callers must pass only class names, lease
// names and counters: never URLs, titles or page content. The file is reset
// once it exceeds 256 KiB.
void AppendNavigationSurfaceDiagnostic(std::string line);

// Measuring mode for the address bar's motion (start arguments, #123/#124):
// one stderr line per animation step with its time, and a slowdown of the
// motion so a picture sequence can show its steps.
inline constexpr char kTraceNavigationMotionSwitch[] =
    "ahoi-trace-navigation-motion";
inline constexpr char kNavigationMotionSlowdownSwitch[] =
    "ahoi-navigation-motion-slowdown";
bool TracesNavigationMotion();
// 1 unless the slowdown switch names a factor from 2 to 50.
int NavigationMotionSlowdown();

// Measuring mode for the Command key (start argument, #122): one stderr line
// per flags-changed event the window's monitor sees, with the event's and the
// browser window's numbers, and per tap or hold the surface acts on.
inline constexpr char kTraceCommandKeySwitch[] = "ahoi-trace-command-key";
bool TracesCommandKey();

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_DIAGNOSTICS_H_
