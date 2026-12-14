// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_SYSTEM_TRANSLATE_H_
#define AHOI_BROWSER_TRANSLATE_SYSTEM_TRANSLATE_H_

namespace ahoi::translate {

class TranslateBridge;

// Apple's Translation framework, reached through
// libahoi_translate_bridge.dylib (ahoi_translate_bridge.swift).

// True from macOS 26.0, the first release whose framework translates without
// a SwiftUI view. Reads only the system version; the page translation UI does
// not exist where this is false.
bool IsSystemTranslationSupported();

// The translator of this Mac. The library is loaded by the first request, on
// a worker thread; a missing or mismatched library answers every request
// with TranslateError::kFailed. Never null, never destroyed. Callbacks run
// on the calling sequence.
TranslateBridge* GetSystemTranslateBridge();

// Opens System Settings > General > Language & Region, where macOS offers
// the translation languages for download. Ahoi downloads none itself.
void OpenSystemTranslationLanguageSettings();

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_SYSTEM_TRANSLATE_H_
