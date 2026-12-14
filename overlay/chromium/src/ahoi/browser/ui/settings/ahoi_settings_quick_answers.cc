// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_prefs.h"
#include "ahoi/browser/privacy/privacy_mode_service.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// Switches of the Ahoi settings page for clean copied links and the command
// bar's direct answers (calculator, `*.new` shortcuts, !bangs) and its
// "search first" choice. All are stored in this page's Profile; every switch
// except "search first" is on by default.

namespace ahoi::settings {
namespace {

// The page's switch keys, mapped to the prefs they write. Nothing else is
// writable through ahoiSetQuickAnswerSetting.
constexpr struct {
  const char* key;
  const char* pref;
} kQuickAnswerSwitches[] = {
    {"cleanLinks", privacy::kCleanCopiedLinksPref},
    {"calculator", command_bar_prefs::kCalculatorEnabledPref},
    {"newDocuments", command_bar_prefs::kNewDocumentShortcutsEnabledPref},
    {"bangs", command_bar_prefs::kBangsEnabledPref},
    {"searchFirst", command_bar_prefs::kSearchFirstPref},
};

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

base::DictValue QuickAnswerLabels() {
  base::DictValue labels;
  labels.Set("title",
             Text("Links und Kommandoleiste", "Links and command bar"));
  labels.Set("cleanLinks", Text("Links ohne Tracking-Parameter kopieren",
                                "Copy links without tracking parameters"));
  labels.Set("cleanLinksDescription",
             Text("„URL kopieren“ und „Links kopieren“ lassen bekannte "
                  "Tracking-Parameter wie utm_source und fbclid weg. Die "
                  "geöffnete Seite bleibt unverändert.",
                  "“Copy URL” and “Copy links” leave out known tracking "
                  "parameters such as utm_source and fbclid. The open page "
                  "stays unchanged."));
  labels.Set("calculator", Text("Rechner in der Kommandoleiste",
                                "Calculator in the command bar"));
  labels.Set("calculatorDescription",
             Text("Eine Rechnung wie 2+2*3 zeigt ihr Ergebnis als erste "
                  "Zeile, die Eingabetaste kopiert es.",
                  "A calculation such as 2+2*3 shows its result as the first "
                  "row; Return copies it."));
  labels.Set("newDocuments", Text("Kürzel für neue Dokumente",
                                  "Shortcuts for new documents"));
  labels.Set("newDocumentsDescription",
             Text("Kürzel wie doc.new, sheet.new oder repo.new erscheinen in "
                  "der Kommandoleiste als benannte Zeile für das neue "
                  "Dokument.",
                  "Shortcuts such as doc.new, sheet.new or repo.new appear in "
                  "the command bar as a named row for the new document."));
  labels.Set("bangs", Text("!Bangs in der Kommandoleiste",
                           "!Bangs in the command bar"));
  labels.Set("bangsDescription",
             Text("Ein Kürzel wie !w Hamburg oder !gh chromium sucht direkt "
                  "auf der genannten Website. Vor der Eingabetaste wird "
                  "nichts gesendet.",
                  "A shortcut such as !w Hamburg or !gh chromium searches the "
                  "named site directly. Nothing is sent before Return."));
  labels.Set("searchFirst", Text("Suche zuerst", "Search first"));
  labels.Set("searchFirstDescription",
             Text("Die Eingabetaste sucht den getippten Text, auch wenn er "
                  "wie eine Adresse aussieht. ⌘↩ sucht immer.",
                  "Return searches what was typed, even when it looks like "
                  "an address. ⌘Return always searches."));
  return labels;
}

bool CanWriteQuickAnswer(const PrefService* prefs, const char* pref) {
  return prefs && prefs->FindPreference(pref) &&
         !prefs->IsManagedPreference(pref);
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildQuickAnswerStatus() const {
  const PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  base::DictValue status;
  for (const auto& answer_switch : kQuickAnswerSwitches) {
    base::DictValue entry;
    entry.Set("enabled", prefs && prefs->FindPreference(answer_switch.pref) &&
                             prefs->GetBoolean(answer_switch.pref));
    entry.Set("canChange", CanWriteQuickAnswer(prefs, answer_switch.pref));
    status.Set(answer_switch.key, std::move(entry));
  }
  status.Set("labels", QuickAnswerLabels());
  return status;
}

void AhoiSettingsHandler::PushQuickAnswerStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-quick-answers-changed",
                    base::Value(BuildQuickAnswerStatus()));
}

void AhoiSettingsHandler::HandleGetQuickAnswerSettings(
    const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (profile_ && !quick_answer_pref_registrar_.prefs()) {
    quick_answer_pref_registrar_.Init(profile_->GetPrefs());
    for (const auto& answer_switch : kQuickAnswerSwitches) {
      quick_answer_pref_registrar_.Add(
          answer_switch.pref,
          base::BindRepeating(&AhoiSettingsHandler::PushQuickAnswerStatus,
                              base::Unretained(this)));
    }
  }
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildQuickAnswerStatus()));
}

void AhoiSettingsHandler::HandleSetQuickAnswerSetting(
    const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() == 3u && args[1].is_string() && args[2].is_bool() &&
      profile_) {
    PrefService* prefs = profile_->GetPrefs();
    for (const auto& answer_switch : kQuickAnswerSwitches) {
      if (args[1].GetString() == answer_switch.key &&
          CanWriteQuickAnswer(prefs, answer_switch.pref)) {
        prefs->SetBoolean(answer_switch.pref, args[2].GetBool());
      }
    }
  }
  // Always answers with the stored state, so a refused write snaps back.
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildQuickAnswerStatus()));
}

}  // namespace ahoi::settings
