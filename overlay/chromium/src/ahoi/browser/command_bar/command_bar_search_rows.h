// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_SEARCH_ROWS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_SEARCH_ROWS_H_

#include <optional>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"

namespace ui {
class KeyEvent;
}  // namespace ui

namespace ahoi {

// Searching text that looks like an address (ARDIA comparison P378/P380):
// Cmd+Return (Ctrl+Return off the Mac) searches exactly the typed text with
// the default engine, and the "Suche zuerst" switch makes that search the
// Enter default ahead of the typed address.

// Cmd+Return on the Mac, Ctrl+Return elsewhere, without Shift or Option
// (Shift+Return previews, Option+Return opens a split).
bool IsForcedSearchKey(const ui::KeyEvent& event);

// The kForcedSearch row for `typed`, or std::nullopt for blank text.
// `engine_name` is the trailing label; empty, a generic one is shown.
std::optional<CommandBarSuggestion> BuildForcedSearchRow(
    std::u16string_view typed,
    std::u16string_view engine_name,
    bool german_labels);

// Whether `typed` names its scheme ("https://", "about:", "file:"): such an
// address is meant as one, so "Suche zuerst" leaves it the default.
bool HasExplicitScheme(std::u16string_view typed);

// "Suche zuerst": when `rows` offer the typed text as an address and it has
// no explicit scheme, `search_row` goes right before that address row and
// becomes the only default. Otherwise `rows` stay as they are.
std::vector<CommandBarSuggestion> ApplySearchFirst(
    std::vector<CommandBarSuggestion> rows,
    std::optional<CommandBarSuggestion> search_row,
    std::u16string_view typed);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_SEARCH_ROWS_H_
