// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_inline_completion.h"

#include <optional>
#include <string>
#include <string_view>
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

}  // namespace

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
