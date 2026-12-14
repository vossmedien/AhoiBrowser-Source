// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_
#define AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_

#include <memory>

class BrowserWindowInterface;
namespace views {
class View;
}

namespace ahoi {

// The toolbar button that translates the page of the active tab on the Mac
// itself and puts the original back (CONCEPT.md in this directory). Returns
// null where the system cannot translate without its own interface, so the
// toolbar then has no such button at all.
std::unique_ptr<views::View> CreateTranslateToolbarButton(
    BrowserWindowInterface* browser);

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_
