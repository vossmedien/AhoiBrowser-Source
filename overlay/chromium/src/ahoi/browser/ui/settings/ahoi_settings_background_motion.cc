// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// "Bewegung des Hintergrunds" under Darstellung (#120, user 22 Nov): the four
// levels of the empty window's sail scene. The page shows them as one choice;
// the handler serves labels, the stored level and whether it may change, and
// pushes a change made elsewhere.

namespace ahoi::settings {
namespace {

using appearance::BackgroundMotion;

struct MotionLevel {
  BackgroundMotion value;
  const char* de;
  const char* en;
  const char* help_de;
  const char* help_en;
};

// The help texts state what each level does, never a load figure: the page
// promises nothing that was not measured on the candidate (#120 review,
// 23 Nov). The measured load lives in the E2E evidence.
constexpr MotionLevel kMotionLevels[] = {
    {BackgroundMotion::kFull, "Voll", "Full",
     "Kamerafahrt, 30 Bilder pro Sekunde. Höchste Last.",
     "Camera drift, 30 frames per second. Highest load."},
    {BackgroundMotion::kBalanced, "Ausgewogen", "Balanced",
     "Standard. Kamerafahrt, 20 Bilder pro Sekunde.",
     "Default. Camera drift, 20 frames per second."},
    {BackgroundMotion::kCalm, "Ruhig", "Calm",
     "Ohne Kamerafahrt, 15 Bilder pro Sekunde.",
     "No camera drift, 15 frames per second."},
    {BackgroundMotion::kOff, "Aus", "Off", "Standbild.", "Still image."},
};

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

bool CanWrite(const PrefService* prefs) {
  return prefs && prefs->FindPreference(appearance::kBackgroundMotionPref) &&
         !prefs->IsManagedPreference(appearance::kBackgroundMotionPref);
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildBackgroundMotionStatus() const {
  const PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  const BackgroundMotion value =
      prefs && prefs->FindPreference(appearance::kBackgroundMotionPref)
          ? appearance::BackgroundMotionFromPref(
                prefs->GetInteger(appearance::kBackgroundMotionPref))
          : appearance::kDefaultBackgroundMotion;
  base::ListValue levels;
  for (const MotionLevel& level : kMotionLevels) {
    levels.Append(base::DictValue()
                      .Set("value", static_cast<int>(level.value))
                      .Set("label", Text(level.de, level.en))
                      .Set("help", Text(level.help_de, level.help_en)));
  }
  return base::DictValue()
      .Set("label", Text("Bewegung des Hintergrunds", "Background motion"))
      .Set("description",
           Text("Für das leere Fenster. „Bewegung reduzieren“ und der "
                "Stromsparmodus zeigen immer das Standbild.",
                "For the empty window. “Reduce motion” and Low Power Mode "
                "always show the still image."))
      .Set("value", static_cast<int>(value))
      .Set("canChange", CanWrite(prefs))
      .Set("levels", std::move(levels));
}

void AhoiSettingsHandler::PushBackgroundMotionStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-background-motion-changed",
                    base::Value(BuildBackgroundMotionStatus()));
}

void AhoiSettingsHandler::HandleGetBackgroundMotion(
    const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (profile_ && !background_motion_pref_registrar_.prefs() &&
      profile_->GetPrefs()->FindPreference(appearance::kBackgroundMotionPref)) {
    background_motion_pref_registrar_.Init(profile_->GetPrefs());
    background_motion_pref_registrar_.Add(
        appearance::kBackgroundMotionPref,
        base::BindRepeating(&AhoiSettingsHandler::PushBackgroundMotionStatus,
                            base::Unretained(this)));
  }
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildBackgroundMotionStatus()));
}

void AhoiSettingsHandler::HandleSetBackgroundMotion(
    const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  if (args.size() == 2u && args[1].is_int() && CanWrite(prefs)) {
    for (const MotionLevel& level : kMotionLevels) {
      if (args[1].GetInt() == static_cast<int>(level.value)) {
        prefs->SetInteger(appearance::kBackgroundMotionPref,
                          static_cast<int>(level.value));
      }
    }
  }
  // Always answers with the stored level, so a refused write snaps back.
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildBackgroundMotionStatus()));
}

}  // namespace ahoi::settings
