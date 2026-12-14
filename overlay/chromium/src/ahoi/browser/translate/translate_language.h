// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_TRANSLATE_LANGUAGE_H_
#define AHOI_BROWSER_TRANSLATE_TRANSLATE_LANGUAGE_H_

#include <string>
#include <string_view>

namespace ahoi::translate {

// Language tags as the browser, a page's `lang` attribute and macOS write
// them ("en-US", "de_DE", "zh-Hant-TW"), reduced to what decides a
// translation. Standard library only, like the segmenter.

// The tag a translation is asked for: the lower-case language alone, except
// for Chinese, where the script decides ("zh-Hans", "zh-Hant"; Taiwan, Hong
// Kong and Macau write traditional characters). Empty for an empty or
// malformed tag.
std::string TranslationLanguage(std::string_view tag);

// True when both tags name the same translation language, so a page needs no
// translation. False when either is empty.
bool SameLanguage(std::string_view left, std::string_view right);

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_TRANSLATE_LANGUAGE_H_
