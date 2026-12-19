// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_inline_completion.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

constexpr std::u16string_view kWwwPrefix = u"www.";
constexpr std::u16string_view kTypedSchemes[] = {u"https://", u"http://"};

bool StartsWithIgnoringCase(std::u16string_view text,
                            std::u16string_view prefix) {
  return base::StartsWith(text, prefix, base::CompareCase::INSENSITIVE_ASCII);
}

// Only text that can be the start of an address completes: no spaces, no
// `!bang` and no local scope (`>`, `@tabs`).
bool IsAddressPrefix(std::u16string_view typed) {
  if (typed.empty() || typed.front() == u'!' || typed.front() == u'>' ||
      typed.front() == u'@') {
    return false;
  }
  for (const char16_t character : typed) {
    if (base::IsUnicodeWhitespace(character)) {
      return false;
    }
  }
  return true;
}

bool IsCompletionCandidate(const CommandBarSuggestion& row) {
  if (row.kind == CommandBarSuggestionKind::kBookmark) {
    return true;
  }
  if (row.kind != CommandBarSuggestionKind::kLocalItem || !row.item) {
    return false;
  }
  switch (row.item->type) {
    case CommandItemType::kOpenTab:
    case CommandItemType::kSavedPage:
    case CommandItemType::kHistory:
      return true;
    default:
      return false;
  }
}

std::optional<GURL> CandidateUrl(const CommandBarSuggestion& row) {
  std::optional<GURL> url = row.destination_url;
  if (!url && row.item) {
    url = row.item->url;
  }
  if (!url || !url->is_valid() || !url->SchemeIsHTTPOrHTTPS() ||
      url->has_username() || url->has_password() || url->host().empty()) {
    return std::nullopt;
  }
  return url;
}

// The address as the user would type it: the scheme only when `typed` has
// one, "www." only when `typed` starts with it, the path only once `typed`
// reaches past the host.
std::optional<std::u16string> CandidateText(std::u16string_view typed,
                                            const GURL& url) {
  std::u16string scheme;
  std::u16string_view rest = typed;
  for (const std::u16string_view prefix : kTypedSchemes) {
    if (StartsWithIgnoringCase(typed, prefix)) {
      scheme = base::StrCat({base::UTF8ToUTF16(url.scheme()), u"://"});
      if (!StartsWithIgnoringCase(scheme, prefix)) {
        return std::nullopt;
      }
      rest = typed.substr(prefix.size());
      break;
    }
  }

  std::u16string host = base::UTF8ToUTF16(url.host());
  if (!StartsWithIgnoringCase(rest, kWwwPrefix) &&
      StartsWithIgnoringCase(host, kWwwPrefix)) {
    host.erase(0u, kWwwPrefix.size());
  }
  if (url.has_port()) {
    host = base::StrCat({host, u":", base::UTF8ToUTF16(url.port())});
  }
  if (rest.find(u'/') == std::u16string_view::npos) {
    return base::StrCat({scheme, host});
  }

  std::u16string address =
      base::StrCat({scheme, host, base::UTF8ToUTF16(url.path())});
  if (url.has_query()) {
    address = base::StrCat({address, u"?", base::UTF8ToUTF16(url.query())});
  }
  if (address.ends_with(u'/')) {
    address.pop_back();
  }
  return address;
}

// A single omitted repeated letter ("vosm" for "vossmedien"). This only
// recognizes a host already in the local results. Never invent a domain.
bool MissingRepeatedLetter(std::u16string_view typed,
                           std::u16string_view host) {
  if (typed.size() < 4 || host.size() <= typed.size()) {
    return false;
  }
  for (size_t i = 1; i < typed.size(); ++i) {
    if (host[i] == host[i - 1] &&
        StartsWithIgnoringCase(host, typed.substr(0, i)) &&
        StartsWithIgnoringCase(host.substr(i + 1), typed.substr(i))) {
      return true;
    }
  }
  return false;
}

}  // namespace

void PreferKnownSiteHome(std::u16string_view input,
                         bool german,
                         std::vector<CommandBarSuggestion>& rows) {
  if (!IsAddressPrefix(input) ||
      input.find_first_of(u"/:?#@") != std::u16string_view::npos ||
      std::ranges::any_of(rows, [](const auto& row) {
        return row.kind == CommandBarSuggestionKind::kSiteSearchProvider ||
               (row.kind == CommandBarSuggestionKind::kInputFallback &&
                row.destination_url.has_value());
      })) {
    return;
  }

  // Preserve a leading command or folder. Typing its name should still
  // invoke it even if a lower-ranked host shares the same prefix.
  const auto selected =
      std::ranges::find_if(rows, &CommandBarSuggestion::is_default);
  const auto first = selected != rows.end() ? selected : rows.begin();
  if (first != rows.end() && first->kind == CommandBarSuggestionKind::kLocalItem &&
      !IsCompletionCandidate(*first)) {
    return;
  }

  auto match = rows.end();
  GURL home;
  bool ambiguous = false;
  for (auto it = rows.begin(); it != rows.end(); ++it) {
    if (!IsCompletionCandidate(*it)) {
      continue;
    }
    const auto url = CandidateUrl(*it);
    if (!url) {
      continue;
    }
    const auto host = CandidateText(input, *url);
    if (!host) {
      continue;
    }
    if (StartsWithIgnoringCase(*host, input)) {
      // Exact prefixes use the same local ranking as inline completion.
      match = it;
      home = url->GetWithEmptyPath();
      ambiguous = false;
      break;
    }
    if (MissingRepeatedLetter(input, *host)) {
      const auto origin = url->GetWithEmptyPath();
      if (match == rows.end()) {
        match = it;
        home = origin;
      } else if (home != origin) {
        ambiguous = true;
      }
    }
  }
  if (match == rows.end() || ambiguous) {
    return;
  }

  // Put the actual target in the list. Return, click, accessibility and
  // previews then agree even after a late search-engine response.
  for (auto& row : rows) {
    row.is_default = false;
  }
  const ui::ImageModel icon = match->icon;
  // Even when the homepage is itself the highest-ranked result, put
  // the best matching subpage ahead of unrelated or remote suggestions.
  auto page = std::ranges::find_if(rows, [&](const auto& row) {
    if (!IsCompletionCandidate(row)) {
      return false;
    }
    const auto url = CandidateUrl(row);
    return url && *url != home && url->GetWithEmptyPath() == home;
  });
  if (page != rows.end()) {
    std::rotate(rows.begin(), page, page + 1);
    rows.front().group = CommandBarSuggestionGroup::kNone;
  }
  auto existing = std::ranges::find_if(rows, [&](const auto& row) {
    return IsCompletionCandidate(row) && row.destination_url == home;
  });
  if (existing != rows.end()) {
    std::rotate(rows.begin(), existing, existing + 1);
  } else {
    CommandBarSuggestion site{
        .kind = CommandBarSuggestionKind::kWebNavigation,
        .title = base::UTF8ToUTF16(home.has_port() ? home.spec()
                                                  : std::string(home.host())),
        .secondary_text = german ? u"Startseite" : u"Homepage",
        .icon = icon,
        .destination_url = home,
    };
    rows.insert(rows.begin(), std::move(site));
  }
  rows.front().group = CommandBarSuggestionGroup::kNone;
  rows.front().is_default = true;
  rows = DeduplicateSuggestionsByDestination(std::move(rows));
}

bool ShouldOfferInlineCompletion(std::u16string_view previous_typed,
                                 std::u16string_view current,
                                 bool caret_at_end_without_selection) {
  return caret_at_end_without_selection &&
         current.size() == previous_typed.size() + 1u &&
         current.starts_with(previous_typed);
}

std::u16string ComputeInlineCompletion(
    std::u16string_view typed,
    const std::vector<CommandBarSuggestion>& rows) {
  if (!IsAddressPrefix(typed)) {
    return {};
  }
  for (const CommandBarSuggestion& row : rows) {
    if (!IsCompletionCandidate(row)) {
      continue;
    }
    const std::optional<GURL> url = CandidateUrl(row);
    if (!url) {
      continue;
    }
    const std::optional<std::u16string> candidate = CandidateText(typed, *url);
    if (candidate && candidate->size() > typed.size() &&
        StartsWithIgnoringCase(*candidate, typed)) {
      return candidate->substr(typed.size());
    }
  }
  return {};
}

std::u16string_view TextWithoutInlineCompletion(
    std::u16string_view text,
    std::u16string_view completion) {
  if (!completion.empty() && text.ends_with(completion)) {
    text.remove_suffix(completion.size());
  }
  return text;
}

}  // namespace ahoi
