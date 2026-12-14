// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_folder_name_suggestion.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

#include "ahoi/browser/ui/sidebar/sidebar_unread_badge.h"

namespace ahoi::sidebar {

namespace {

constexpr size_t kMinimumPages = 2;
constexpr size_t kMinimumNameLength = 2;
constexpr size_t kMaximumNameLength = 40;
constexpr size_t kMinimumWordLength = 3;

// Words that say nothing about what a set of pages is about.
constexpr std::array<std::u16string_view, 40> kFillerWords = {
    u"and",  u"are",   u"auf",  u"aus",   u"bei",  u"das",        u"dem",
    u"den",  u"der",   u"des",  u"die",   u"ein",  u"eine",       u"for",
    u"from", u"für",   u"home", u"how",   u"http", u"https",      u"ist",
    u"mit",  u"nach",  u"new",  u"nicht", u"not",  u"page",       u"seite",
    u"the",  u"und",   u"von",  u"was",   u"what", u"with",       u"www",
    u"you",  u"your",  u"zum",  u"zur",   u"startseite",
};

bool IsSpace(char16_t character) {
  return character == u' ' || character == u'\t' || character == u' ';
}

bool IsAsciiDigit(char16_t character) {
  return character >= u'0' && character <= u'9';
}

// Marks pages put between the parts of a title: "Page - Site", "Site | Page".
bool IsPartMark(char16_t character) {
  switch (character) {
    case u'-':
    case u'|':
    case u':':
    case u'·':  // middle dot
    case u'»':  // right guillemet
    case u'–':  // en dash
    case u'—':  // em dash
    case u'•':  // bullet
    case u'›':  // single right guillemet
      return true;
    default:
      return false;
  }
}

bool IsWordCharacter(char16_t character) {
  if (IsAsciiDigit(character) || (character >= u'a' && character <= u'z') ||
      (character >= u'A' && character <= u'Z')) {
    return true;
  }
  if (character < 0x00C0 || character == 0x00D7 || character == 0x00F7) {
    return false;  // ASCII and Latin-1 punctuation, the times and division sign
  }
  if (character >= 0x2000 && character <= 0x2BFF) {
    return false;  // general punctuation, arrows and symbols
  }
  if (character >= 0x3000 && character <= 0x303F) {
    return false;  // CJK punctuation
  }
  // Surrogate halves (emoji and rare scripts) never form a word here.
  return character < 0xD800 || character > 0xDFFF;
}

// Folds ASCII and Latin-1 capitals, which covers the German umlauts. Other
// scripts compare as written.
char16_t FoldCase(char16_t character) {
  if (character >= u'A' && character <= u'Z') {
    return static_cast<char16_t>(character + 0x20);
  }
  if (character >= 0x00C0 && character <= 0x00DE && character != 0x00D7) {
    return static_cast<char16_t>(character + 0x20);
  }
  return character;
}

std::u16string Fold(std::u16string_view text) {
  std::u16string folded(text);
  std::ranges::transform(folded, folded.begin(), FoldCase);
  return folded;
}

std::u16string_view Trim(std::u16string_view text) {
  while (!text.empty() && IsSpace(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && IsSpace(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

// A name names something: it has a letter and a sensible length.
bool IsUsableName(std::u16string_view name) {
  return name.size() >= kMinimumNameLength &&
         name.size() <= kMaximumNameLength &&
         std::ranges::any_of(name, [](char16_t character) {
           return IsWordCharacter(character) && !IsAsciiDigit(character);
         });
}

// The parts of "Issues · vossmedien/ahoi · GitHub": a mark only separates
// when spaces surround it, so "Re: plan" and "T-Shirt" stay whole.
std::vector<std::u16string_view> TitleParts(std::u16string_view title) {
  std::vector<std::u16string_view> parts;
  size_t part_start = 0;
  size_t position = 0;
  const auto add_part = [&](size_t end) {
    const std::u16string_view part =
        Trim(title.substr(part_start, end - part_start));
    if (IsUsableName(part)) {
      parts.push_back(part);
    }
  };
  while (position < title.size()) {
    if (!IsSpace(title[position])) {
      ++position;
      continue;
    }
    size_t mark_end = position + 1;
    while (mark_end < title.size() && IsPartMark(title[mark_end])) {
      ++mark_end;
    }
    if (mark_end > position + 1 && mark_end < title.size() &&
        IsSpace(title[mark_end])) {
      add_part(position);
      part_start = mark_end + 1;
      // The closing space may open the next mark: "a - | b".
      position = mark_end;
    } else {
      ++position;
    }
  }
  add_part(title.size());
  return parts;
}

std::vector<std::u16string_view> TitleWords(std::u16string_view title) {
  std::vector<std::u16string_view> words;
  size_t position = 0;
  while (position < title.size()) {
    while (position < title.size() && !IsWordCharacter(title[position])) {
      ++position;
    }
    const size_t word_start = position;
    while (position < title.size() && IsWordCharacter(title[position])) {
      ++position;
    }
    const std::u16string_view word =
        title.substr(word_start, position - word_start);
    if (word.size() >= kMinimumWordLength && IsUsableName(word) &&
        !std::ranges::contains(kFillerWords, Fold(word))) {
      words.push_back(word);
    }
  }
  return words;
}

// Counts on how many pages each name occurs, whatever its capitals.
class NameTally {
 public:
  void AddPage(const std::vector<std::u16string_view>& names) {
    ++page_;
    for (const std::u16string_view name : names) {
      const std::u16string key = Fold(name);
      auto entry = std::ranges::find(entries_, key, &Entry::key);
      if (entry == entries_.end()) {
        entries_.push_back(
            {.key = key, .spelling = std::u16string(name), .last_page = 0});
        entry = entries_.end() - 1;
      }
      if (entry->last_page != page_) {
        entry->last_page = page_;
        ++entry->pages;
      }
    }
  }

  // The name on the most pages, when that is more than half of
  // `page_count` and at least two. Among equals the longer one wins with
  // `prefer_longer`, otherwise the one seen first.
  std::u16string Winner(size_t page_count, bool prefer_longer) const {
    const Entry* winner = nullptr;
    for (const Entry& entry : entries_) {
      if (entry.pages < kMinimumPages || entry.pages * 2 <= page_count) {
        continue;
      }
      if (!winner || entry.pages > winner->pages ||
          (prefer_longer && entry.pages == winner->pages &&
           entry.key.size() > winner->key.size())) {
        winner = &entry;
      }
    }
    return winner ? winner->spelling : std::u16string();
  }

 private:
  struct Entry {
    std::u16string key;
    // As first written.
    std::u16string spelling;
    size_t pages = 0;
    size_t last_page = 0;
  };

  std::vector<Entry> entries_;
  size_t page_ = 0;
};

// "github.com" for "www.github.com"; empty unless every page has this host.
std::u16string SharedHost(const std::vector<FolderNamePage>& pages) {
  std::string_view host = pages.front().host;
  for (const FolderNamePage& page : pages) {
    if (page.host != host) {
      return std::u16string();
    }
  }
  constexpr std::string_view kWww = "www.";
  if (host.starts_with(kWww)) {
    host.remove_prefix(kWww.size());
  }
  std::u16string name;
  for (const char character : host) {
    if (static_cast<unsigned char>(character) > 0x7F) {
      return std::u16string();
    }
    name.push_back(static_cast<char16_t>(character));
  }
  return IsUsableName(name) ? name : std::u16string();
}

}  // namespace

std::u16string SuggestFolderName(const std::vector<FolderNamePage>& pages) {
  if (pages.size() < kMinimumPages) {
    return std::u16string();
  }

  std::vector<std::u16string> titles;
  for (const FolderNamePage& page : pages) {
    std::optional<UnreadTitle> unread = ParseUnreadTitle(page.title);
    std::u16string title(Trim(unread ? unread->title : page.title));
    if (!title.empty()) {
      titles.push_back(std::move(title));
    }
  }

  NameTally parts;
  for (const std::u16string& title : titles) {
    parts.AddPage(TitleParts(title));
  }
  std::u16string name = parts.Winner(titles.size(), /*prefer_longer=*/false);
  if (!name.empty()) {
    return name;
  }

  name = SharedHost(pages);
  if (!name.empty()) {
    return name;
  }

  NameTally words;
  for (const std::u16string& title : titles) {
    words.AddPage(TitleWords(title));
  }
  return words.Winner(titles.size(), /*prefer_longer=*/true);
}

}  // namespace ahoi::sidebar
