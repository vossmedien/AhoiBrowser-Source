// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// Link-Peek switches of the Ahoi settings page. They write the same Profile
// prefs as the sidebar's context menu; a change from either place shows in
// the other without a reload.

namespace ahoi::settings {
namespace {

// The page's switch keys, mapped to the prefs they write. Nothing else is
// writable through ahoiSetPeekSetting.
constexpr struct {
  const char* key;
  const char* pref;
} kPeekSwitches[] = {
    {"shiftClick", popup::kPeekOnShiftClickPref},
    {"savedPages", popup::kAutoPeekFromSavedPagesPref},
};

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

base::DictValue PeekLabels() {
  base::DictValue labels;
  labels.Set("title", Text("Peek", "Peek"));
  labels.Set("shiftClick",
             Text("Shift-Klick öffnet Peek", "Shift-click opens Peek"));
  labels.Set("shiftClickDescription",
             Text("Ein Link mit gedrückter Umschalttaste öffnet sich als "
                  "Vorschau über der Seite statt in einem neuen Fenster.",
                  "Shift-clicking a link opens it as a preview over the page "
                  "instead of in a new window."));
  labels.Set("savedPages", Text("Links aus gespeicherten Seiten als Peek",
                                "Links from saved pages open in Peek"));
  labels.Set("savedPagesDescription",
             Text("Ein Link von einer gespeicherten Seite zu einer anderen "
                  "Website öffnet sich als Vorschau, die gespeicherte Seite "
                  "bleibt stehen.",
                  "A link from a saved page to another website opens as a "
                  "preview, so the saved page stays where it is."));
  return labels;
}

bool CanWritePeek(const PrefService* prefs, const char* pref) {
  return prefs && prefs->FindPreference(pref) &&
         !prefs->IsManagedPreference(pref);
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildPeekStatus() const {
  const PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  base::DictValue status;
  for (const auto& peek_switch : kPeekSwitches) {
    base::DictValue entry;
    entry.Set("enabled", prefs && prefs->FindPreference(peek_switch.pref) &&
                             prefs->GetBoolean(peek_switch.pref));
    entry.Set("canChange", CanWritePeek(prefs, peek_switch.pref));
    status.Set(peek_switch.key, std::move(entry));
  }
  status.Set("labels", PeekLabels());
  return status;
}

void AhoiSettingsHandler::PushPeekStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-peek-changed", base::Value(BuildPeekStatus()));
}

void AhoiSettingsHandler::HandleGetPeekSettings(const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (profile_ && !peek_pref_registrar_.prefs()) {
    peek_pref_registrar_.Init(profile_->GetPrefs());
    for (const auto& peek_switch : kPeekSwitches) {
      peek_pref_registrar_.Add(
          peek_switch.pref,
          base::BindRepeating(&AhoiSettingsHandler::PushPeekStatus,
                              base::Unretained(this)));
    }
  }
  ResolveJavascriptCallback(args.front(), base::Value(BuildPeekStatus()));
}

void AhoiSettingsHandler::HandleSetPeekSetting(const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() == 3u && args[1].is_string() && args[2].is_bool() &&
      profile_) {
    PrefService* prefs = profile_->GetPrefs();
    for (const auto& peek_switch : kPeekSwitches) {
      if (args[1].GetString() == peek_switch.key &&
          CanWritePeek(prefs, peek_switch.pref)) {
        prefs->SetBoolean(peek_switch.pref, args[2].GetBool());
      }
    }
  }
  // Always answers with the stored state, so a refused write snaps back.
  ResolveJavascriptCallback(args.front(), base::Value(BuildPeekStatus()));
}

}  // namespace ahoi::settings
