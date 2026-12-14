// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/startup/first_run_presets.h"

#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "components/prefs/pref_service.h"

namespace ahoi::startup {

namespace {

void SetIfUserModifiable(PrefService* prefs, const char* path, bool value) {
  const PrefService::Preference* pref = prefs->FindPreference(path);
  if (pref && pref->IsUserModifiable()) {
    prefs->SetBoolean(path, value);
  }
}

}  // namespace

void ApplyFirstRunPreset(PrefService* prefs, const FirstRunPreset& preset) {
  if (!prefs) {
    return;
  }
  // Also false while a policy on Chromium's bookmark bar decides the section.
  if (appearance::CanToggleSidebarBookmarkShelf(*prefs)) {
    prefs->SetBoolean(appearance::kSidebarBookmarkShelfVisiblePref,
                      preset.sidebar_bookmarks_visible);
  }
  SetIfUserModifiable(prefs, popup::kAutoPeekFromSavedPagesPref,
                      preset.auto_peek_from_saved_pages);
  SetIfUserModifiable(prefs, popup::kPeekOnShiftClickPref,
                      preset.peek_on_shift_click);
  if (preset.continue_last_session) {
    // Refuses a managed startup mode itself.
    session::SetStartupMode(prefs, session::StartupMode::kContinue);
  }
}

}  // namespace ahoi::startup
