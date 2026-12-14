// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_bookmark_rows.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace ahoi {

namespace {

std::u16string DomainLabel(const GURL& url) {
  std::string_view host = url.host();
  if (host.starts_with("www.")) {
    host.remove_prefix(4u);
  }
  return base::UTF8ToUTF16(host);
}

bool IsLocalRowOfType(const CommandBarSuggestion& row, CommandItemType type) {
  return row.kind == CommandBarSuggestionKind::kLocalItem && row.item &&
         row.item->type == type;
}

bool ShowsDestination(const CommandBarSuggestion& row, const GURL& url) {
  return row.destination_url.has_value() && *row.destination_url == url;
}

}  // namespace

std::vector<CommandBarSuggestion> BuildBookmarkRows(
    const std::vector<CommandBarBookmarkMatch>& matches,
    bool german_labels,
    size_t max_rows) {
  std::vector<CommandBarSuggestion> rows;
  for (const CommandBarBookmarkMatch& match : matches) {
    if (rows.size() >= max_rows) {
      break;
    }
    const GURL& url = match.url;
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() ||
        url.has_username() || url.has_password()) {
      continue;
    }
    if (std::ranges::any_of(rows, [&url](const CommandBarSuggestion& row) {
          return ShowsDestination(row, url);
        })) {
      continue;
    }
    const std::u16string_view title =
        base::TrimWhitespace(match.title, base::TRIM_ALL);
    rows.push_back({
        .kind = CommandBarSuggestionKind::kBookmark,
        .title = title.empty() ? DomainLabel(url) : std::u16string(title),
        .subtitle = DomainLabel(url),
        .secondary_text = german_labels ? u"Lesezeichen" : u"Bookmark",
        .destination_url = url,
    });
  }
  return rows;
}

std::vector<CommandBarSuggestion> MergeBookmarkRows(
    std::vector<CommandBarSuggestion> local,
    std::vector<CommandBarSuggestion> bookmarks,
    size_t max_rows) {
  std::vector<CommandBarSuggestion> remaining;
  for (CommandBarSuggestion& bookmark : bookmarks) {
    const GURL& url = *bookmark.destination_url;
    const auto same_address = std::ranges::find_if(
        local, [&url](const CommandBarSuggestion& row) {
          return ShowsDestination(row, url);
        });
    if (same_address == local.end()) {
      remaining.push_back(std::move(bookmark));
    } else if (IsLocalRowOfType(*same_address, CommandItemType::kHistory)) {
      if (bookmark.icon.IsEmpty()) {
        bookmark.icon = same_address->icon;
      }
      *same_address = std::move(bookmark);
    }
    // An open tab or saved page for the address stays the richer row.
  }
  const auto first_history =
      std::ranges::find_if(local, [](const CommandBarSuggestion& row) {
        return IsLocalRowOfType(row, CommandItemType::kHistory);
      });
  local.insert(first_history, std::make_move_iterator(remaining.begin()),
               std::make_move_iterator(remaining.end()));
  if (local.size() > max_rows) {
    local.resize(max_rows);
  }
  return local;
}

}  // namespace ahoi
