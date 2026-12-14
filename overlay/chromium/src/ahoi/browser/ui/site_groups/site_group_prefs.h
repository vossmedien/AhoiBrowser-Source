// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_

#include "ahoi/browser/ui/site_groups/site_group_core.h"

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace ahoi::site_groups {

// One dictionary in schemas/site-groups.schema.json form: version, threshold
// and the rule list. Device-local like the appearance prefs (A1), so it is
// deliberately absent from the browser setup sync allowlist.
inline constexpr char kSiteGroupsSettingsPref[] = "ahoi.site_groups.settings";

// Registered next to ahoi::appearance::RegisterProfilePrefs. The pref default
// is an empty dictionary, which GetSiteGroupSettings() reads as
// DefaultSettings(); a profile that never saved the setting therefore follows a
// later base-set revision instead of a frozen copy of D4.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// The stored settings, or DefaultSettings() when the pref is unregistered,
// empty or rejected by the strict schema and SG-M3 parse.
SiteGroupSettings GetSiteGroupSettings(const PrefService& prefs);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_
