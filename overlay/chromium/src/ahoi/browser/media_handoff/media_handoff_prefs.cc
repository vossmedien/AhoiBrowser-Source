// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff_prefs.h"

#include "base/check.h"
#include "base/values.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/pref_registry/pref_registry_syncable.h"

namespace ahoi::media_handoff {
namespace {

bool IsSitePref(std::string_view pref) {
  return pref == kSafariSitesPref || pref == kNoNoticeSitesPref;
}

}  // namespace

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  // No SYNCABLE flag: rules stay on this device (plan V1.2).
  registry->RegisterListPref(kSafariSitesPref);
  registry->RegisterListPref(kNoNoticeSitesPref);
}

bool HasSite(const PrefService& prefs, const char* pref, std::string_view site) {
  CHECK(IsSitePref(pref));
  if (site.empty()) {
    return false;
  }
  for (const base::Value& entry : prefs.GetList(pref)) {
    if (entry.is_string() && entry.GetString() == site) {
      return true;
    }
  }
  return false;
}

bool AddSite(PrefService& prefs, const char* pref, std::string_view site) {
  if (site.empty() || HasSite(prefs, pref, site)) {
    return false;
  }
  ScopedListPrefUpdate(&prefs, pref)->Append(std::string(site));
  return true;
}

bool RemoveSite(PrefService& prefs, const char* pref, std::string_view site) {
  if (!HasSite(prefs, pref, site)) {
    return false;
  }
  ScopedListPrefUpdate(&prefs, pref)->EraseIf([site](const base::Value& entry) {
    return entry.is_string() && entry.GetString() == site;
  });
  return true;
}

std::vector<std::string> Sites(const PrefService& prefs, const char* pref) {
  CHECK(IsSitePref(pref));
  std::vector<std::string> sites;
  for (const base::Value& entry : prefs.GetList(pref)) {
    if (entry.is_string() && !entry.GetString().empty()) {
      sites.push_back(entry.GetString());
    }
  }
  return sites;
}

}  // namespace ahoi::media_handoff
