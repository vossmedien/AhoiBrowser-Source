// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_CATALOG_H_
#define AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_CATALOG_H_

#include <vector>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"

namespace ahoi::shortcuts {

std::vector<ShortcutCommand> BuildShortcutCatalog();

}  // namespace ahoi::shortcuts

#endif  // AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_CATALOG_H_
