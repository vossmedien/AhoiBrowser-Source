// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_text.h"

#include <string>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

constexpr char kEllipsis[] = "\xE2\x80\xA6";  // U+2026

bool IsInvisibleControl(char16_t c) {
  return c < 0x20 || c == 0x7F || (c >= 0x80 && c <= 0x9F) || c == 0x200E ||
         c == 0x200F || (c >= 0x202A && c <= 0x202E) ||
         (c >= 0x2066 && c <= 0x2069);
}

bool IsSpace(char16_t c) {
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0x0B ||
         c == 0x0C || c == 0x00A0 || c == 0x2028 || c == 0x2029;
}

// Whitespace runs become one space; other controls disappear.
std::string Clean(std::string_view text) {
  const std::u16string wide = base::UTF8ToUTF16(text);
  std::u16string kept;
  kept.reserve(wide.size());
  bool pending_space = false;
  for (char16_t c : wide) {
    if (IsSpace(c)) {
      pending_space = !kept.empty();
      continue;
    }
    if (IsInvisibleControl(c)) {
      continue;
    }
    if (pending_space) {
      kept.push_back(u' ');
      pending_space = false;
    }
    kept.push_back(c);
  }
  return base::UTF16ToUTF8(kept);
}

std::string Cut(std::string text, size_t max_bytes) {
  if (text.size() <= max_bytes) {
    return text;
  }
  const size_t room =
      max_bytes > sizeof(kEllipsis) - 1 ? max_bytes - (sizeof(kEllipsis) - 1)
                                        : 0;
  std::string cut;
  base::TruncateUTF8ToByteSize(text, room, &cut);
  return cut + kEllipsis;
}

}  // namespace

std::string DisplayClientName(std::string_view name) {
  std::string cleaned = Cut(Clean(name), kMaxDisplayClientNameBytes);
  return cleaned.empty() ? std::string("Client") : cleaned;
}

std::string OneLine(std::string_view text, size_t max_bytes) {
  return Cut(Clean(text), max_bytes);
}

std::string UrlWithoutQuery(const GURL& url) {
  if (!url.is_valid()) {
    return std::string();
  }
  if (!url.IsStandard()) {
    return std::string(url.scheme()) + ":";
  }
  GURL::Replacements strip;
  strip.ClearQuery();
  strip.ClearRef();
  strip.ClearUsername();
  strip.ClearPassword();
  return url.ReplaceComponents(strip).spec();
}

std::string TextWithoutUrlQueries(std::string_view text) {
  constexpr std::string_view kStops = "\"'<>()[]{}`";
  constexpr std::string_view kTrailing = ".,;:!";
  std::string out;
  size_t pos = 0;
  while (pos < text.size()) {
    const size_t mark = text.find("://", pos);
    if (mark == std::string_view::npos) {
      break;
    }
    // RFC 3986 scheme: a letter, then letters, digits, "+", "-" or ".".
    size_t start = mark;
    while (start > pos && (base::IsAsciiAlphaNumeric(text[start - 1]) ||
                           text[start - 1] == '+' || text[start - 1] == '-' ||
                           text[start - 1] == '.')) {
      --start;
    }
    while (start < mark && !base::IsAsciiAlpha(text[start])) {
      ++start;
    }
    size_t end = mark + 3;
    while (end < text.size() && !base::IsAsciiWhitespace(text[end]) &&
           kStops.find(text[end]) == std::string_view::npos) {
      ++end;
    }
    // Sentence punctuation after a URL is not part of it.
    while (end > mark + 3 && kTrailing.find(text[end - 1]) != kTrailing.npos) {
      --end;
    }
    out.append(text.substr(pos, start - pos));
    const std::string_view candidate = text.substr(start, end - start);
    const size_t secret = candidate.find_first_of("?#@");
    const GURL url{std::string(candidate)};
    if (start == mark || secret == std::string_view::npos || !url.is_valid()) {
      // Nothing to hide: keep the text exactly as the page wrote it.
      out.append(candidate);
    } else if (url.IsStandard()) {
      out += UrlWithoutQuery(url);
    } else {
      out.append(candidate.substr(0, candidate.find_first_of("?#")));
    }
    pos = end;
  }
  out.append(text.substr(pos));
  return out;
}

}  // namespace ahoi::control
