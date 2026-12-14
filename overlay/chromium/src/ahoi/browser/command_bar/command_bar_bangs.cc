// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_bangs.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

// One catalog entry. `search_prefix` ends where the escaped words follow;
// `german_*` variants apply when the UI is German and the site has them.
struct Bang {
  std::string_view bang;
  std::u16string_view name;
  std::string_view home;
  std::string_view search_prefix;
  std::string_view german_home = {};
  std::string_view german_search_prefix = {};
};

constexpr Bang kBangs[] = {
    {"g", u"Google", "https://www.google.com/",
     "https://www.google.com/search?q="},
    {"ddg", u"DuckDuckGo", "https://duckduckgo.com/",
     "https://duckduckgo.com/?q="},
    {"w", u"Wikipedia", "https://en.wikipedia.org/",
     "https://en.wikipedia.org/w/index.php?search=", "https://de.wikipedia.org/",
     "https://de.wikipedia.org/w/index.php?search="},
    {"yt", u"YouTube", "https://www.youtube.com/",
     "https://www.youtube.com/results?search_query="},
    {"gh", u"GitHub", "https://github.com/", "https://github.com/search?q="},
    {"so", u"Stack Overflow", "https://stackoverflow.com/",
     "https://stackoverflow.com/search?q="},
    {"mdn", u"MDN", "https://developer.mozilla.org/",
     "https://developer.mozilla.org/search?q="},
    {"osm", u"OpenStreetMap", "https://www.openstreetmap.org/",
     "https://www.openstreetmap.org/search?query="},
    {"maps", u"Google Maps", "https://www.google.com/maps/",
     "https://www.google.com/maps/search/?api=1&query="},
    {"imdb", u"IMDb", "https://www.imdb.com/", "https://www.imdb.com/find/?q="},
    {"r", u"Reddit", "https://www.reddit.com/",
     "https://www.reddit.com/search/?q="},
};

// "!" followed by ASCII letters and digits only.
bool IsBangToken(std::u16string_view token) {
  if (token.size() < 2u || token.front() != u'!') {
    return false;
  }
  for (const char16_t character : token.substr(1u)) {
    if (!base::IsAsciiAlphaNumeric(character)) {
      return false;
    }
  }
  return true;
}

std::vector<std::u16string_view> SplitWords(std::u16string_view input) {
  return base::SplitStringPiece(input, base::kWhitespaceUTF16,
                                base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY);
}

const Bang* FindBang(std::u16string_view token) {
  if (!IsBangToken(token)) {
    return nullptr;
  }
  const std::u16string_view name = token.substr(1u);
  const std::string lowered = base::ToLowerASCII(base::UTF16ToUTF8(name));
  for (const Bang& bang : kBangs) {
    if (bang.bang == lowered) {
      return &bang;
    }
  }
  return nullptr;
}

}  // namespace

std::optional<CommandBarSuggestion> BuildCommandBarBangRow(
    std::u16string_view input,
    const CommandBarBangOptions& options) {
  if (!options.enabled) {
    return std::nullopt;
  }
  std::vector<std::u16string_view> words = SplitWords(input);
  if (words.empty()) {
    return std::nullopt;
  }
  const Bang* bang = FindBang(words.front());
  if (bang) {
    words.erase(words.begin());
  } else if (words.size() > 1u) {
    bang = FindBang(words.back());
    words.pop_back();
  }
  if (!bang) {
    return std::nullopt;
  }

  const bool german_site =
      options.german_labels && !bang->german_search_prefix.empty();
  const std::u16string terms = base::JoinString(words, u" ");
  const std::string destination =
      terms.empty()
          ? std::string(german_site ? bang->german_home : bang->home)
          : base::StrCat(
                {german_site ? bang->german_search_prefix
                             : bang->search_prefix,
                 base::EscapeQueryParamValue(base::UTF16ToUTF8(terms),
                                             /*use_plus=*/true)});
  const std::u16string name(bang->name);
  std::u16string subtitle;
  if (terms.empty()) {
    subtitle = options.german_labels ? base::StrCat({name, u" öffnen"})
                                     : base::StrCat({u"Open ", name});
  } else {
    subtitle = options.german_labels
                   ? base::StrCat({u"Auf ", name, u" suchen"})
                   : base::StrCat({u"Search ", name});
  }
  return CommandBarSuggestion{
      .kind = CommandBarSuggestionKind::kBang,
      .title = terms.empty() ? name : terms,
      .subtitle = std::move(subtitle),
      .secondary_text = base::StrCat({u"!", base::ASCIIToUTF16(bang->bang)}),
      .destination_url = GURL(destination),
      .is_default = true,
  };
}

bool LooksLikeCommandBarBang(std::u16string_view input) {
  const std::vector<std::u16string_view> words = SplitWords(input);
  if (words.empty()) {
    return false;
  }
  return words.front() == u"!" || IsBangToken(words.front()) ||
         IsBangToken(words.back());
}

}  // namespace ahoi
