// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_HISTORY_MOUSE_BUTTON_H_
#define AHOI_BROWSER_NAVIGATION_HISTORY_MOUSE_BUTTON_H_

namespace ui {
class MouseEvent;
}  // namespace ui

namespace ahoi {

enum class HistoryMouseButtonDirection {
  kNone = 0,
  kBack = 1,
  kForward = 2,
};

// Resolves macOS/Views mouse side buttons (buttons 3/4, mapped to
// ui::EF_BACK_MOUSE_BUTTON and ui::EF_FORWARD_MOUSE_BUTTON) into a browser
// history navigation direction. Returns kNone for primary, secondary, middle
// or unmapped buttons.
HistoryMouseButtonDirection ResolveHistoryMouseButton(
    const ui::MouseEvent& event);

// Returns true when `event` is a press of a browser Back/Forward mouse side
// button that BrowserView should claim so the corresponding release arrives.
bool IsHistoryMouseButtonPress(const ui::MouseEvent& event);

// Returns the history direction when `event` is a release of a browser
// Back/Forward mouse side button, or kNone otherwise.
HistoryMouseButtonDirection ResolveHistoryMouseButtonRelease(
    const ui::MouseEvent& event);

}  // namespace ahoi

#endif  // AHOI_BROWSER_NAVIGATION_HISTORY_MOUSE_BUTTON_H_
