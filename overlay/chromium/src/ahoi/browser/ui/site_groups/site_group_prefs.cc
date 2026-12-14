// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_prefs.h"

#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace ahoi::site_groups {

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterDictionaryPref(kSiteGroupsSettingsPref);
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

}  // namespace ahoi::site_groups
