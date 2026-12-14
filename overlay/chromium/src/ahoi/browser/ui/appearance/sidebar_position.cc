// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/sidebar_position.h"

#include "components/prefs/pref_service.h"

namespace ahoi::appearance {

SidebarPosition GetSidebarPosition(const PrefService& prefs) {
  return prefs.FindPreference(kSidebarPositionPref)
             ? NormalizeSidebarPosition(prefs.GetInteger(kSidebarPositionPref))
             : SidebarPosition::kLeft;
}

bool CanChangeSidebarPosition(const PrefService& prefs) {
  const auto* preference = prefs.FindPreference(kSidebarPositionPref);
  return preference && preference->IsUserModifiable();
}

bool SetSidebarPosition(PrefService& prefs, SidebarPosition position) {
  if (!CanChangeSidebarPosition(prefs)) {
    return false;
  }
  prefs.SetInteger(kSidebarPositionPref, static_cast<int>(position));
  return true;
}

}  // namespace ahoi::appearance
