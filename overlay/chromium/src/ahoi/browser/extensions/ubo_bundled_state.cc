// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/extensions/ubo_bundled_state.h"

#include <string>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace ahoi::extensions {

namespace {

bool IsWritable(const PrefService* prefs, const char* name) {
  return prefs && prefs->FindPreference(name) &&
         !prefs->IsManagedPreference(name);
}

}  // namespace

void RegisterUboBundledProfilePrefs(
    user_prefs::PrefRegistrySyncable* registry) {
  // Plain registration keeps every value local to this device and profile.
  registry->RegisterStringPref(kUboBundledHandledVersionPref, std::string());
  registry->RegisterBooleanPref(kUboBundledUserRemovedPref, false);
  registry->RegisterBooleanPref(kUboBundledNoticePendingPref, false);
}

UboBundledAction DecideUboBundledAction(const UboBundledInputs& inputs) {
  if (!inputs.classic_enabled || !inputs.bundle_provisioned ||
      inputs.user_removed) {
    return UboBundledAction::kNone;
  }
  if (inputs.classic_installed) {
    if (inputs.classic_authorized) {
      return UboBundledAction::kRecordHandled;
    }
    if (!inputs.former_classic_installed &&
        inputs.handled_version_matches_current &&
        inputs.classic_disabled_for_mv2) {
      return UboBundledAction::kReauthorize;
    }
    return UboBundledAction::kConflict;
  }
  if (inputs.former_classic_installed) {
    return UboBundledAction::kConflict;
  }
  // A profile that already handled the bundle lost Classic without the
  // user's removal mark (for example a corrupted install that Chromium
  // dropped). It saw the notice before, so the reinstall stays silent.
  if (inputs.handled_before || inputs.new_profile) {
    return UboBundledAction::kInstall;
  }
  return UboBundledAction::kInstallWithNotice;
}

bool ReadUboBundledUserRemoved(const PrefService& prefs) {
  return prefs.FindPreference(kUboBundledUserRemovedPref) &&
         prefs.GetBoolean(kUboBundledUserRemovedPref);
}

bool ReadUboBundledHandled(const PrefService& prefs) {
  return prefs.FindPreference(kUboBundledHandledVersionPref) &&
         !prefs.GetString(kUboBundledHandledVersionPref).empty();
}

bool ReadUboBundledHandledMatchesCurrent(const PrefService& prefs) {
  return prefs.FindPreference(kUboBundledHandledVersionPref) &&
         prefs.GetString(kUboBundledHandledVersionPref) == kUboClassicVersion;
}

bool ReadUboBundledNoticePending(const PrefService& prefs) {
  return prefs.FindPreference(kUboBundledNoticePendingPref) &&
         prefs.GetBoolean(kUboBundledNoticePendingPref);
}

void WriteUboBundledUserRemoved(PrefService* prefs, bool removed) {
  if (IsWritable(prefs, kUboBundledUserRemovedPref)) {
    prefs->SetBoolean(kUboBundledUserRemovedPref, removed);
  }
  if (removed) {
    ClearUboBundledNoticePending(prefs);
  }
}

void WriteUboBundledHandled(PrefService* prefs, bool notice_pending) {
  if (IsWritable(prefs, kUboBundledHandledVersionPref)) {
    prefs->SetString(kUboBundledHandledVersionPref, kUboClassicVersion);
  }
  if (notice_pending && IsWritable(prefs, kUboBundledNoticePendingPref)) {
    prefs->SetBoolean(kUboBundledNoticePendingPref, true);
  }
}

void ClearUboBundledNoticePending(PrefService* prefs) {
  if (IsWritable(prefs, kUboBundledNoticePendingPref)) {
    prefs->SetBoolean(kUboBundledNoticePendingPref, false);
  }
}

}  // namespace ahoi::extensions
