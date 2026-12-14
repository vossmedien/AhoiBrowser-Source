// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The window edge the Ahoi sidebar sits on (issue #59 criterion 2). The
// layout reads it through patch 0230; the stored choice lives in appearance.

#include <utility>

#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "base/functional/callback.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"

namespace ahoi::sidebar {

bool IsBrowserSidebarOnTrailingEdge(const PrefService& prefs) {
  return prefs.FindPreference(appearance::kSidebarPositionPref) &&
         appearance::GetSidebarPosition(prefs) ==
             appearance::SidebarPosition::kRight;
}

void ToggleBrowserSidebarPosition(PrefService& prefs) {
  if (prefs.FindPreference(appearance::kSidebarPositionPref)) {
    appearance::SetSidebarPosition(prefs,
                                   IsBrowserSidebarOnTrailingEdge(prefs)
                                       ? appearance::SidebarPosition::kLeft
                                       : appearance::SidebarPosition::kRight);
  }
}

void ObserveBrowserSidebarPosition(PrefChangeRegistrar& registrar,
                                   base::RepeatingClosure on_change) {
  if (registrar.prefs() &&
      registrar.prefs()->FindPreference(appearance::kSidebarPositionPref)) {
    registrar.Add(appearance::kSidebarPositionPref, std::move(on_change));
  }
}

}  // namespace ahoi::sidebar
