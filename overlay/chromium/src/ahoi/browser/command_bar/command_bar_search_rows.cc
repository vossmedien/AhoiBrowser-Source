// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_search_rows.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/string_util.h"
#include "build/build_config.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace ahoi {

namespace {

constexpr std::u16string_view kSchemeOnlyPrefixes[] = {
    u"about:", u"chrome:", u"data:", u"file:", u"mailto:", u"view-source:"};

bool IsTypedAddressRow(const CommandBarSuggestion& row) {
  return row.kind == CommandBarSuggestionKind::kInputFallback &&
         row.destination_url.has_value();
}

}  // namespace

bool IsForcedSearchKey(const ui::KeyEvent& event) {
#if BUILDFLAG(IS_MAC)
  const bool platform_modifier = event.IsCommandDown();
#else
  const bool platform_modifier = event.IsControlDown();
#endif
  return event.key_code() == ui::VKEY_RETURN && platform_modifier &&
         !event.IsShiftDown() && !event.IsAltDown();
}

std::optional<CommandBarSuggestion> BuildForcedSearchRow(
    std::u16string_view typed,
    std::u16string_view engine_name,
    bool german_labels) {
  const std::u16string_view terms =
      base::TrimWhitespace(typed, base::TRIM_ALL);
  if (terms.empty()) {
    return std::nullopt;
  }
  std::u16string label(engine_name);
  if (label.empty()) {
    label = german_labels ? u"Suchen" : u"Search";
  }
  return CommandBarSuggestion{
      .kind = CommandBarSuggestionKind::kForcedSearch,
      .title = std::u16string(terms),
      .secondary_text = std::move(label),
      .engine_name = std::u16string(engine_name),
  };
}

bool HasExplicitScheme(std::u16string_view typed) {
  const std::u16string_view text = base::TrimWhitespace(typed, base::TRIM_ALL);
  if (text.find(u"://") != std::u16string_view::npos) {
    return true;
  }
  return std::ranges::any_of(
      kSchemeOnlyPrefixes, [text](std::u16string_view prefix) {
        return base::StartsWith(text, prefix,
                                base::CompareCase::INSENSITIVE_ASCII);
      });
}

std::vector<CommandBarSuggestion> ApplySearchFirst(
    std::vector<CommandBarSuggestion> rows,
    std::optional<CommandBarSuggestion> search_row,
    std::u16string_view typed) {
  if (!search_row || HasExplicitScheme(typed)) {
    return rows;
  }
  const auto address = std::ranges::find_if(rows, IsTypedAddressRow);
  if (address == rows.end()) {
    return rows;
  }
  for (CommandBarSuggestion& row : rows) {
    row.is_default = false;
  }
  search_row->is_default = true;
  search_row->group = address->group;
  rows.insert(address, std::move(*search_row));
  return rows;
}

}  // namespace ahoi
