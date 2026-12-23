// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_prefs.h"

#include <utility>

#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "base/strings/strcat.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace ahoi::site_groups {

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterDictionaryPref(kSiteGroupsSettingsPref);
  registry->RegisterBooleanPref(kSiteGroupsEnabledPref, false);
  registry->RegisterListPref(kSiteGroupsCollapsedPref);
}

SiteGroupSettings GetSiteGroupSettings(const PrefService& prefs) {
  if (!prefs.FindPreference(kSiteGroupsSettingsPref)) {
    return DefaultSettings();
  }
  const auto settings =
      SettingsFromValue(prefs.GetDict(kSiteGroupsSettingsPref));
  if (!settings.has_value()) {
    return DefaultSettings();
  }
  return *settings;
}

bool CanChangeSiteGroups(const PrefService& prefs) {
  return prefs.FindPreference(kSiteGroupsSettingsPref) &&
         !prefs.IsManagedPreference(kSiteGroupsSettingsPref) &&
         !prefs.IsManagedPreference(kSiteGroupsEnabledPref);
}

bool SetSiteGroupSettings(PrefService& prefs,
                          const SiteGroupSettings& settings) {
  if (!CanChangeSiteGroups(prefs)) {
    return false;
  }
  prefs.SetDict(kSiteGroupsSettingsPref, SettingsToValue(settings));
  return true;
}

bool AreSiteGroupsEnabled(const PrefService& prefs) {
  return prefs.FindPreference(kSiteGroupsEnabledPref) &&
         prefs.GetBoolean(kSiteGroupsEnabledPref);
}

bool IsSiteGroupCollapsed(const PrefService& prefs,
                          std::string_view space_id,
                          std::string_view key) {
  return prefs.FindPreference(kSiteGroupsCollapsedPref) &&
         prefs.GetList(kSiteGroupsCollapsedPref)
             .contains(base::StrCat({space_id, "/", key}));
}

void SetSiteGroupCollapsed(PrefService& prefs,
                           std::string_view space_id,
                           std::string_view key,
                           bool collapsed) {
  if (!prefs.FindPreference(kSiteGroupsCollapsedPref) ||
      IsSiteGroupCollapsed(prefs, space_id, key) == collapsed) {
    return;
  }
  base::ListValue groups = prefs.GetList(kSiteGroupsCollapsedPref).Clone();
  const std::string entry = base::StrCat({space_id, "/", key});
  if (collapsed) {
    groups.Append(entry);
  } else {
    groups.EraseValue(base::Value(entry));
  }
  prefs.SetList(kSiteGroupsCollapsedPref, std::move(groups));
}

void ForgetCollapsedSiteGroups(PrefService& prefs,
                               const std::set<std::string>& existing_spaces) {
  if (!prefs.FindPreference(kSiteGroupsCollapsedPref)) {
    return;
  }
  base::ListValue groups = prefs.GetList(kSiteGroupsCollapsedPref).Clone();
  const auto is_orphan = [&](const base::Value& entry) {
    return !entry.is_string() ||
           !existing_spaces.contains(
               entry.GetString().substr(0, entry.GetString().find('/')));
  };
  if (groups.EraseIf(is_orphan) > 0) {
    prefs.SetList(kSiteGroupsCollapsedPref, std::move(groups));
  }
}

}  // namespace ahoi::site_groups
