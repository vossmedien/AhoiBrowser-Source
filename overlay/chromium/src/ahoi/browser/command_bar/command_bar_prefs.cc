// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_prefs.h"

#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace ahoi::command_bar_prefs {

namespace {

bool IsOnUnlessSwitchedOff(const PrefService& prefs, const char* path) {
  return !prefs.FindPreference(path) || prefs.GetBoolean(path);
}

}  // namespace

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterBooleanPref(kCalculatorEnabledPref, true);
  registry->RegisterBooleanPref(kNewDocumentShortcutsEnabledPref, true);
  registry->RegisterBooleanPref(kBangsEnabledPref, true);
  registry->RegisterBooleanPref(kSearchFirstPref, false);
}

bool IsCalculatorEnabled(const PrefService& prefs) {
  return IsOnUnlessSwitchedOff(prefs, kCalculatorEnabledPref);
}

bool IsNewDocumentShortcutsEnabled(const PrefService& prefs) {
  return IsOnUnlessSwitchedOff(prefs, kNewDocumentShortcutsEnabledPref);
}

bool IsBangsEnabled(const PrefService& prefs) {
  return IsOnUnlessSwitchedOff(prefs, kBangsEnabledPref);
}

bool IsSearchFirst(const PrefService& prefs) {
  return prefs.FindPreference(kSearchFirstPref) &&
         prefs.GetBoolean(kSearchFirstPref);
}

}  // namespace ahoi::command_bar_prefs
