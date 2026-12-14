// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_STRINGS_H_
#define AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_STRINGS_H_

#include <string>

#include "ahoi/browser/translate/page_translator.h"

namespace ahoi::translate {

// The wording of the translate button and its notice, German or English by
// the language of the interface (see CONCEPT.md). It moves to GRIT with the
// patch that puts the button into the toolbar.

// "de" or "en": the language the texts below are written in, and therefore
// the one language names inside them have to be in.
std::string TextLanguage();

// What a click on the button does in `state`; tooltip and accessible name.
std::u16string ButtonLabel(PageTranslator::State state);

// Accessible title of the notice.
std::u16string NoticeTitle();

// One sentence on why the page was not translated. `source` and `target`
// are the names of the two languages in TextLanguage().
std::u16string IssueMessage(TranslationIssue::Kind kind,
                            const std::u16string& source,
                            const std::u16string& target);

// Label of the button that opens the system's language settings.
std::u16string OpenSettingsLabel();

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_STRINGS_H_
