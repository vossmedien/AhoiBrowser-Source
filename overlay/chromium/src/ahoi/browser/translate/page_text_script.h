// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_PAGE_TEXT_SCRIPT_H_
#define AHOI_BROWSER_TRANSLATE_PAGE_TEXT_SCRIPT_H_

#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/translate/translate_segmenter.h"
#include "base/values.h"

namespace ahoi::translate {

// The scripts that read a page's text and write a translation back. They run
// in an isolated world of the page's main frame: the page's own scripts see
// neither them nor their bookkeeping, and they call nothing but the DOM.
//
// A page is only ever changed through the `nodeValue` of text nodes it
// already has (and `document.title`), so no markup, attribute or listener of
// the page is touched and nothing a translation contains can become markup.

// What the page hands over: its visible wording, text node by text node.
struct PageText {
  PageText();
  PageText(PageText&&);
  PageText& operator=(PageText&&);
  ~PageText();

  // The `lang` attribute of the document, possibly empty or wrong.
  std::string language_hint;
  // Id 0 is the document title; text nodes count from 1 in page order.
  std::vector<PageTextNode> nodes;
  // The page had more text than one translation takes on.
  bool truncated = false;
};

// Collects the text nodes of the page and remembers them under their ids.
// Text in scripts, styles, code, form fields, editable regions and anything
// marked translate="no" or class="notranslate" is left out. A translation
// that is still applied is undone first.
std::string ExtractPageTextScript();

// Replaces the text of the given nodes. A node the page has changed or
// removed since the extraction keeps what the page put there. The script
// evaluates to the number of nodes written.
std::string ApplyTranslationScript(const std::vector<PageTextNode>& updates);

// Puts the original text back wherever the translation is still in place,
// and forgets the page's nodes. Evaluates to the number of nodes restored.
std::string RestorePageTextScript();

// The value ExtractPageTextScript() evaluated to, or nothing when it is not
// of that shape (for example because the frame went away).
std::optional<PageText> ParsePageText(const base::Value& value);

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_PAGE_TEXT_SCRIPT_H_
