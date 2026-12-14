// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREFS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREFS_H_

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace ahoi::command_bar_prefs {

// The command bar's direct answers (command_bar_quick_answers.h). Both are on
// by default and device-local until the setup-sync catalog lists them.
inline constexpr char kCalculatorEnabledPref[] =
    "ahoi.command_bar.calculator_enabled";
inline constexpr char kNewDocumentShortcutsEnabledPref[] =
    "ahoi.command_bar.new_document_shortcuts_enabled";
// `!bangs` (command_bar_bangs.h): on by default; off, "!w" is ordinary text.
inline constexpr char kBangsEnabledPref[] = "ahoi.command_bar.bangs_enabled";
// "Suche zuerst": a typed address-like text offers the default engine's
// search as the Enter default before the address. Off by default.
inline constexpr char kSearchFirstPref[] = "ahoi.command_bar.search_first";

// Called from ahoi::sidebar::RegisterProfilePrefs, the registration seam the
// command bar's window surface already has.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// On while the pref is unavailable, like the registered default.
bool IsCalculatorEnabled(const PrefService& prefs);
bool IsNewDocumentShortcutsEnabled(const PrefService& prefs);
bool IsBangsEnabled(const PrefService& prefs);

// Off while the pref is unavailable, like the registered default.
bool IsSearchFirst(const PrefService& prefs);

}  // namespace ahoi::command_bar_prefs

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREFS_H_
