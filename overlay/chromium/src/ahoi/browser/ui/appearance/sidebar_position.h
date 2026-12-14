// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_POSITION_H_
#define AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_POSITION_H_

class PrefService;

namespace ahoi::appearance {

// The window edge the sidebar sits at. Local presentation only: the fitting
// side depends on the screen, so it does not take part in browser setup sync.
inline constexpr char kSidebarPositionPref[] =
    "ahoi.appearance.sidebar_position";

// Persisted values; never reorder. Left preserves the existing geometry.
enum class SidebarPosition { kLeft = 0, kRight = 1 };

constexpr SidebarPosition NormalizeSidebarPosition(int value) {
  return value == 1 ? SidebarPosition::kRight : SidebarPosition::kLeft;
}

SidebarPosition GetSidebarPosition(const PrefService& prefs);
bool CanChangeSidebarPosition(const PrefService& prefs);
// Stores the user's choice; a policy-controlled position stays untouched.
bool SetSidebarPosition(PrefService& prefs, SidebarPosition position);

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_POSITION_H_
