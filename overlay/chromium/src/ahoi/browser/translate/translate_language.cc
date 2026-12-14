// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_language.h"

#include <vector>

namespace ahoi::translate {

namespace {

char ToLowerAscii(char character) {
  return character >= 'A' && character <= 'Z'
             ? static_cast<char>(character - 'A' + 'a')
             : character;
}

bool IsAsciiLetter(char character) {
  const char lower = ToLowerAscii(character);
  return lower >= 'a' && lower <= 'z';
}

// Lower-case subtags; "-" and "_" both separate.
std::vector<std::string> Subtags(std::string_view tag) {
  std::vector<std::string> subtags(1);
  for (char character : tag) {
    if (character == '-' || character == '_') {
      subtags.emplace_back();
    } else {
      subtags.back().push_back(ToLowerAscii(character));
    }
  }
  return subtags;
}

}  // namespace

std::string TranslationLanguage(std::string_view tag) {
  const std::vector<std::string> subtags = Subtags(tag);
  const std::string& language = subtags.front();
  if (language.size() < 2 || language.size() > 3) {
    return std::string();
  }
  for (char character : language) {
    if (!IsAsciiLetter(character)) {
      return std::string();
    }
  }
  // Codes that stand for "no particular language".
  if (language == "und" || language == "mul" || language == "mis" ||
      language == "zxx") {
    return std::string();
  }
  if (language != "zh") {
    return language;
  }
  bool traditional = false;
  for (size_t index = 1; index < subtags.size(); ++index) {
    const std::string& subtag = subtags[index];
    if (subtag == "hans") {
      return "zh-Hans";
    }
    if (subtag == "hant") {
      return "zh-Hant";
    }
    if (subtag == "tw" || subtag == "hk" || subtag == "mo") {
      traditional = true;
    }
  }
  return traditional ? "zh-Hant" : "zh-Hans";
}

bool SameLanguage(std::string_view left, std::string_view right) {
  const std::string left_language = TranslationLanguage(left);
  return !left_language.empty() &&
         left_language == TranslationLanguage(right);
}

}  // namespace ahoi::translate
