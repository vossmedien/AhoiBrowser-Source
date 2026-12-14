// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EXTENSIONS_UBO_BUNDLED_NOTICE_H_
#define AHOI_BROWSER_UI_EXTENSIONS_UBO_BUNDLED_NOTICE_H_

#include <string>

namespace ahoi::extensions {

// The one-time notice for an existing profile that received the bundled uBO
// copy (V2, AK3): "Behalten" or "Entfernen". It opens in the profile's
// normal window as soon as one exists and the install finished; it is
// acknowledged as it opens, so it never shows twice. Installed by the first
// browser window's command controller (idempotent); lives for the rest of the
// process.
void InstallUboBundledNoticeTracking();

// The notice text; names uBO Lite when it stays installed next to Classic.
std::u16string UboBundledNoticeMessage(bool lite_installed);

}  // namespace ahoi::extensions

#endif  // AHOI_BROWSER_UI_EXTENSIONS_UBO_BUNDLED_NOTICE_H_
