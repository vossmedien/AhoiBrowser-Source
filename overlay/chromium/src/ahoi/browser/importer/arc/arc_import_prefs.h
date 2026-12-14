// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_PREFS_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_PREFS_H_

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace ahoi::importer::arc {

// Device-local because the mirrored source is the local Arc installation, not
// a portable Ahoi profile value. Enabling it makes the Arc sidebar
// authoritative for every Workspace derived from Arc until it is disabled.
inline constexpr char kArcSidebarMirrorEnabledPref[] =
    "ahoi.arc_sidebar_mirror.enabled";
inline constexpr char kArcSidebarMirrorFoldersAsWorkspacesPref[] =
    "ahoi.arc_sidebar_mirror.folders_as_workspaces";
// A successful first pass records which Workspaces are mirror-owned. Only
// those may be updated or removed; manually created Ahoi Workspaces are never
// touched by the mirror.
inline constexpr char kArcSidebarMirrorLayoutInitializedPref[] =
    "ahoi.arc_sidebar_mirror.layout_initialized";
inline constexpr char kArcSidebarMirrorWorkspaceIdsPref[] =
    "ahoi.arc_sidebar_mirror.workspace_ids";

// Registered by ArcImportServiceFactory::RegisterProfilePrefs().
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_PREFS_H_
