// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_unread_badge.h"

#include <cstddef>

namespace ahoi::sidebar {

namespace {

constexpr size_t kMaximumCountDigits = 4;
constexpr int kMaximumBadgeCount = 99;

bool IsTitleSpace(char16_t character) {
  // Space, tab and the no-break space some pages put after the count.
  return character == u' ' || character == u'\t' || character == u' ';
}

bool IsDigit(char16_t character) {
  return character >= u'0' && character <= u'9';
}

size_t SkipSpaces(std::u16string_view text, size_t position) {
  while (position < text.size() && IsTitleSpace(text[position])) {
    ++position;
  }
  return position;
}

}  // namespace

std::optional<UnreadTitle> ParseUnreadTitle(std::u16string_view title) {
  size_t position = SkipSpaces(title, 0);
  if (position >= title.size() || title[position] != u'(') {
    return std::nullopt;
  }
  ++position;

  int count = 0;
  size_t digits = 0;
  while (position < title.size() && IsDigit(title[position])) {
    if (++digits > kMaximumCountDigits) {
      return std::nullopt;
    }
    count = count * 10 + (title[position] - u'0');
    ++position;
  }
  if (digits == 0 || count == 0) {
    return std::nullopt;
  }
  if (position < title.size() && title[position] == u'+') {
    ++position;
  }
  if (position >= title.size() || title[position] != u')') {
    return std::nullopt;
  }
  ++position;

  // The count stands apart from the name: "(3) Inbox", never "(3)D models".
  const size_t name_start = SkipSpaces(title, position);
  if (name_start == position || name_start >= title.size()) {
    return std::nullopt;
  }
  size_t name_end = title.size();
  while (name_end > name_start && IsTitleSpace(title[name_end - 1])) {
    --name_end;
  }
  return UnreadTitle{
      .count = count,
      .title = std::u16string(title.substr(name_start, name_end - name_start))};
}

std::u16string UnreadBadgeText(int count) {
  if (count > kMaximumBadgeCount) {
    return u"99+";
  }
  std::u16string text;
  if (count >= 10) {
    text.push_back(static_cast<char16_t>(u'0' + count / 10));
  }
  text.push_back(static_cast<char16_t>(u'0' + (count < 0 ? 0 : count % 10)));
  return text;
}

}  // namespace ahoi::sidebar
