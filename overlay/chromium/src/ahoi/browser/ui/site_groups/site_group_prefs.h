// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_

#include <set>
#include <string>
#include <string_view>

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
// The feature itself; off until the user turns it on (D4).
inline constexpr char kSiteGroupsEnabledPref[] = "ahoi.site_groups.enabled";
// "<space id>/<group key>" of every closed group (SG-U1).
inline constexpr char kSiteGroupsCollapsedPref[] = "ahoi.site_groups.collapsed";

// Registered next to ahoi::appearance::RegisterProfilePrefs. The pref default
// is an empty dictionary, which GetSiteGroupSettings() reads as
// DefaultSettings(); a profile that never saved the setting therefore follows a
// later base-set revision instead of a frozen copy of D4.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// The stored settings, or DefaultSettings() when the pref is unregistered,
// empty or rejected by the strict schema and SG-M3 parse.
SiteGroupSettings GetSiteGroupSettings(const PrefService& prefs);

// False when an unregistered or managed preference refuses the change.
bool SetSiteGroupSettings(PrefService& prefs, const SiteGroupSettings& settings);
bool CanChangeSiteGroups(const PrefService& prefs);

bool AreSiteGroupsEnabled(const PrefService& prefs);

bool IsSiteGroupCollapsed(const PrefService& prefs,
                          std::string_view space_id,
                          std::string_view key);
void SetSiteGroupCollapsed(PrefService& prefs,
                           std::string_view space_id,
                           std::string_view key,
                           bool collapsed);
// Forgets the closed groups of spaces that no longer exist (SG-R3).
void ForgetCollapsedSiteGroups(PrefService& prefs,
                               const std::set<std::string>& existing_spaces);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PREFS_H_
