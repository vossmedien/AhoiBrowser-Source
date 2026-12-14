// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_QUICK_ANSWERS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_QUICK_ANSWERS_H_

#include <optional>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"

namespace ahoi {

// Direct answers the command bar derives from the typed text alone, with no
// request and no local index: a calculator result and the `*.new` shortcuts
// (command_bar_calculator.h). At most one applies to an input; it leads the
// list and is what Return accepts.

struct CommandBarQuickAnswerOptions {
  bool calculator_enabled = true;
  bool new_document_shortcuts_enabled = true;
  // The UI language is German; otherwise the labels are English.
  bool german_labels = false;
};

// The answer row for `input`: kCalculatorResult carries the result as its
// title (Return copies it), kNewDocument its https destination.
std::optional<CommandBarSuggestion> BuildCommandBarQuickAnswer(
    std::u16string_view input,
    const CommandBarQuickAnswerOptions& options);

// Puts `answer` first and makes it the only default row. A typed-address row
// for the same host is dropped: it is the same action without the label.
std::vector<CommandBarSuggestion> AddCommandBarQuickAnswer(
    std::optional<CommandBarSuggestion> answer,
    std::vector<CommandBarSuggestion> rows);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_QUICK_ANSWERS_H_
