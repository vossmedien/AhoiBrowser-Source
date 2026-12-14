// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_prefs.h"

#include "components/pref_registry/pref_registry_syncable.h"

namespace ahoi::importer::arc {

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterBooleanPref(kArcSidebarMirrorEnabledPref, false);
  registry->RegisterBooleanPref(kArcSidebarMirrorFoldersAsWorkspacesPref,
                                false);
  registry->RegisterBooleanPref(kArcSidebarMirrorLayoutInitializedPref, false);
  registry->RegisterListPref(kArcSidebarMirrorWorkspaceIdsPref);
}

}  // namespace ahoi::importer::arc
