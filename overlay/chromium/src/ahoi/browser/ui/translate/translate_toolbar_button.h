// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_
#define AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_

#include <memory>

#include "base/callback_list.h"
#include "base/functional/callback.h"

class BrowserWindowInterface;
namespace views {
class View;
}

namespace ahoi {

// The toolbar button that translates the page of the active tab on the Mac
// itself and puts the original back (CONCEPT.md in this directory). Returns
// null where the system cannot translate without its own interface, so the
// toolbar then has no such button at all. While an empty workspace shows no
// page, the button is disabled and leaves the hidden active tab alone.
std::unique_ptr<views::View> CreateTranslateToolbarButton(
    BrowserWindowInterface* browser);

// The same button on any system, with the empty workspace surface of the
// BrowserView replaced by `empty_state_visible` and `empty_state_changed`.
std::unique_ptr<views::View> CreateTranslateToolbarButtonForTesting(
    BrowserWindowInterface* browser,
    base::RepeatingCallback<bool()> empty_state_visible,
    base::RepeatingClosureList& empty_state_changed);

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_TRANSLATE_TRANSLATE_TOOLBAR_BUTTON_H_
