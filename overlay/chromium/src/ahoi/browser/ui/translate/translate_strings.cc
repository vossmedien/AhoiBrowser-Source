// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/translate/translate_strings.h"

#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/utf_string_conversions.h"

namespace ahoi::translate {

namespace {

bool German() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

std::u16string Text(const char* de, const char* en) {
  return base::UTF8ToUTF16(German() ? de : en);
}

}  // namespace

std::string TextLanguage() {
  return German() ? "de" : "en";
}

std::u16string ButtonLabel(PageTranslator::State state) {
  switch (state) {
    case PageTranslator::State::kIdle:
      return Text("Seite übersetzen", "Translate page");
    case PageTranslator::State::kWorking:
      return Text("Übersetzung abbrechen", "Cancel translation");
    case PageTranslator::State::kTranslated:
      return Text("Original anzeigen", "Show original");
  }
}

std::u16string NoticeTitle() {
  return Text("Übersetzung", "Translation");
}

std::u16string IssueMessage(TranslationIssue::Kind kind,
                            const std::u16string& source,
                            const std::u16string& target) {
  // A sentence that needs a language name it does not have says less
  // rather than leaving a gap.
  const bool named = !source.empty() && !target.empty();
  switch (kind) {
    case TranslationIssue::Kind::kNoText:
      return Text("Auf dieser Seite wurde kein übersetzbarer Text gefunden.",
                  "No translatable text was found on this page.");
    case TranslationIssue::Kind::kSameLanguage:
      return target.empty()
                 ? Text("Diese Seite ist bereits in der Zielsprache.",
                        "This page is already in the target language.")
                 : Text("Diese Seite ist bereits auf ",
                        "This page is already in ") +
                       target + u".";
    case TranslationIssue::Kind::kLanguagePackMissing:
      return (named ? Text("Für ", "No language pack for ") + source +
                          Text(" nach ", " to ") + target +
                          Text(" ist auf diesem Mac kein Sprachpaket geladen.",
                               " is installed on this Mac.")
                    : Text("Für diese Sprachen ist auf diesem Mac kein "
                           "Sprachpaket geladen.",
                           "No language pack for these languages is "
                           "installed on this Mac.")) +
             Text(" macOS lädt es unter Systemeinstellungen › Allgemein › "
                  "Sprache & Region › Übersetzungssprachen.",
                  " macOS downloads it in System Settings › General › "
                  "Language & Region › Translation Languages.");
    case TranslationIssue::Kind::kUnsupportedLanguages:
      return named ? Text("macOS kann ", "macOS cannot translate ") + source +
                         Text(" nicht nach ", " to ") + target +
                         Text(" übersetzen.", ".")
                   : Text("macOS kann diese Seite nicht übersetzen.",
                          "macOS cannot translate this page.");
    case TranslationIssue::Kind::kFailed:
      return Text("Die Übersetzung ist fehlgeschlagen.",
                  "The translation failed.");
  }
}

std::u16string OpenSettingsLabel() {
  return Text("Systemeinstellungen öffnen", "Open System Settings");
}

}  // namespace ahoi::translate
