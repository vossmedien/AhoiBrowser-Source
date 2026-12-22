// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_quick_answers.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_calculator.h"
#include "ahoi/browser/command_bar/command_bar_unit_conversion.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

// The typed expression without surrounding spaces and the optional "=".
std::u16string ExpressionLabel(std::u16string_view input) {
  std::u16string_view expression =
      base::TrimWhitespace(input, base::TRIM_ALL);
  if (!expression.empty() && expression.back() == u'=') {
    expression.remove_suffix(1u);
  }
  expression = base::TrimWhitespace(expression, base::TRIM_ALL);
  return base::StrCat({expression, u" ="});
}

bool IsTypedAddressForHost(const CommandBarSuggestion& row,
                           const GURL& destination) {
  return row.kind == CommandBarSuggestionKind::kInputFallback &&
         row.destination_url.has_value() &&
         row.destination_url->host() == destination.host();
}

}  // namespace

std::optional<CommandBarSuggestion> BuildCommandBarQuickAnswer(
    std::u16string_view input,
    const CommandBarQuickAnswerOptions& options) {
  if (options.new_document_shortcuts_enabled) {
    if (const std::optional<NewDocumentShortcut> shortcut =
            ResolveNewDocumentShortcut(input)) {
      return CommandBarSuggestion{
          .kind = CommandBarSuggestionKind::kNewDocument,
          .title = std::u16string(options.german_labels
                                      ? shortcut->german_title
                                      : shortcut->english_title),
          .subtitle = base::ASCIIToUTF16(shortcut->shortcut),
          .secondary_text = options.german_labels ? u"Kürzel" : u"Shortcut",
          .destination_url =
              GURL(base::StrCat({"https://", shortcut->shortcut, "/"})),
          .is_default = true,
      };
    }
  }
  if (options.calculator_enabled) {
    if (const std::optional<CommandBarUnitConversion> conversion =
            EvaluateUnitConversionInput(input)) {
      return CommandBarSuggestion{
          .kind = CommandBarSuggestionKind::kCalculatorResult,
          .title = conversion->result,
          .subtitle = conversion->equation,
          .secondary_text = options.german_labels ? u"Kopieren" : u"Copy",
          .is_default = true,
      };
    }
    if (std::optional<std::u16string> result =
            EvaluateCalculatorInput(input)) {
      return CommandBarSuggestion{
          .kind = CommandBarSuggestionKind::kCalculatorResult,
          .title = std::move(*result),
          .subtitle = ExpressionLabel(input),
          .secondary_text = options.german_labels ? u"Kopieren" : u"Copy",
          .is_default = true,
      };
    }
  }
  return std::nullopt;
}

std::vector<CommandBarSuggestion> AddCommandBarQuickAnswer(
    std::optional<CommandBarSuggestion> answer,
    std::vector<CommandBarSuggestion> rows) {
  if (!answer.has_value()) {
    return rows;
  }
  if (answer->destination_url.has_value()) {
    std::erase_if(rows, [&answer](const CommandBarSuggestion& row) {
      return IsTypedAddressForHost(row, *answer->destination_url);
    });
  }
  for (CommandBarSuggestion& row : rows) {
    row.is_default = false;
  }
  answer->is_default = true;
  rows.insert(rows.begin(), std::move(*answer));
  return rows;
}

}  // namespace ahoi
