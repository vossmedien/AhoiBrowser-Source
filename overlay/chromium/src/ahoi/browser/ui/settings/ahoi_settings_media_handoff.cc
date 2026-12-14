// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "ahoi/browser/media_handoff/media_handoff_prefs.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// Safari handoff lists of the Ahoi settings page (ADR 0014): sites that always
// open in Safari and sites without the notice. Both are added from the in-tab
// notice and can only be removed here; they stay on this device.

namespace ahoi::settings {
namespace {

// The page's list keys, mapped to the prefs they read. Nothing else is
// writable through ahoiRemoveMediaHandoffSite.
constexpr struct {
  const char* key;
  const char* pref;
} kHandoffLists[] = {
    {"safari", media_handoff::kSafariSitesPref},
    {"noNotice", media_handoff::kNoNoticeSitesPref},
};

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

base::DictValue MediaHandoffLabels() {
  base::DictValue labels;
  labels.Set("title", Text("Safari-Übergabe", "Safari handoff"));
  labels.Set("description",
             Text("Seiten mit DRM oder H.264 übergibt Ahoi auf Wunsch an "
                  "Safari. Nur die Seitenadresse wird übergeben. Die Listen "
                  "bleiben auf diesem Mac.",
                  "Ahoi offers to hand pages with DRM or H.264 to Safari. Only "
                  "the page address is shared. The lists stay on this Mac."));
  labels.Set("safari", Text("Immer in Safari öffnen", "Always open in Safari"));
  labels.Set("noNotice", Text("Nicht mehr fragen", "Don't ask again"));
  labels.Set("empty", Text("Keine Websites", "No websites"));
  labels.Set("remove", Text("Entfernen", "Remove"));
  return labels;
}

bool HasHandoffPrefs(const PrefService* prefs) {
  for (const auto& list : kHandoffLists) {
    if (!prefs || !prefs->FindPreference(list.pref)) {
      return false;
    }
  }
  return true;
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildMediaHandoffStatus() const {
  const PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  base::DictValue status;
  for (const auto& list : kHandoffLists) {
    base::ListValue sites;
    if (HasHandoffPrefs(prefs)) {
      for (const std::string& site : media_handoff::Sites(*prefs, list.pref)) {
        sites.Append(site);
      }
    }
    status.Set(list.key, std::move(sites));
  }
  status.Set("labels", MediaHandoffLabels());
  return status;
}

void AhoiSettingsHandler::PushMediaHandoffStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-media-handoff-changed",
                    base::Value(BuildMediaHandoffStatus()));
}

void AhoiSettingsHandler::HandleGetMediaHandoffSites(
    const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (profile_ && HasHandoffPrefs(profile_->GetPrefs()) &&
      !media_handoff_pref_registrar_.prefs()) {
    media_handoff_pref_registrar_.Init(profile_->GetPrefs());
    for (const auto& list : kHandoffLists) {
      media_handoff_pref_registrar_.Add(
          list.pref,
          base::BindRepeating(&AhoiSettingsHandler::PushMediaHandoffStatus,
                              base::Unretained(this)));
    }
  }
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildMediaHandoffStatus()));
}

void AhoiSettingsHandler::HandleRemoveMediaHandoffSite(
    const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() == 3u && args[1].is_string() && args[2].is_string() &&
      profile_ && HasHandoffPrefs(profile_->GetPrefs())) {
    for (const auto& list : kHandoffLists) {
      if (args[1].GetString() == list.key) {
        media_handoff::RemoveSite(*profile_->GetPrefs(), list.pref,
                                  args[2].GetString());
      }
    }
  }
  // Always answers with the stored lists.
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildMediaHandoffStatus()));
}

}  // namespace ahoi::settings
