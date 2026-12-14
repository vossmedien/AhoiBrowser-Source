// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/translate/translate_strings.h"

#include "base/test/icu_test_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

using Kind = TranslationIssue::Kind;
using State = PageTranslator::State;

TEST(TranslateStringsTest, GermanInterface) {
  base::test::ScopedRestoreICUDefaultLocale restore("de");

  EXPECT_EQ("de", TextLanguage());
  EXPECT_EQ(u"Seite übersetzen", ButtonLabel(State::kIdle));
  EXPECT_EQ(u"Übersetzung abbrechen", ButtonLabel(State::kWorking));
  EXPECT_EQ(u"Original anzeigen", ButtonLabel(State::kTranslated));
  EXPECT_EQ(u"Diese Seite ist bereits auf Deutsch.",
            IssueMessage(Kind::kSameLanguage, u"Deutsch", u"Deutsch"));
  EXPECT_EQ(u"macOS kann Griechisch nicht nach Deutsch übersetzen.",
            IssueMessage(Kind::kUnsupportedLanguages, u"Griechisch",
                         u"Deutsch"));
  EXPECT_EQ(u"Für Japanisch nach Deutsch ist auf diesem Mac kein Sprachpaket "
            u"geladen. macOS lädt es unter Systemeinstellungen › Allgemein › "
            u"Sprache & Region › Übersetzungssprachen.",
            IssueMessage(Kind::kLanguagePackMissing, u"Japanisch",
                         u"Deutsch"));
  EXPECT_EQ(u"Systemeinstellungen öffnen", OpenSettingsLabel());
}

TEST(TranslateStringsTest, EveryOtherInterfaceReadsEnglish) {
  base::test::ScopedRestoreICUDefaultLocale restore("fr");

  EXPECT_EQ("en", TextLanguage());
  EXPECT_EQ(u"Translate page", ButtonLabel(State::kIdle));
  EXPECT_EQ(u"Cancel translation", ButtonLabel(State::kWorking));
  EXPECT_EQ(u"Show original", ButtonLabel(State::kTranslated));
  EXPECT_EQ(u"This page is already in German.",
            IssueMessage(Kind::kSameLanguage, u"German", u"German"));
  EXPECT_EQ(u"macOS cannot translate Greek to German.",
            IssueMessage(Kind::kUnsupportedLanguages, u"Greek", u"German"));
  EXPECT_EQ(u"No language pack for Japanese to German is installed on this "
            u"Mac. macOS downloads it in System Settings › General › "
            u"Language & Region › Translation Languages.",
            IssueMessage(Kind::kLanguagePackMissing, u"Japanese", u"German"));
  EXPECT_EQ(u"No translatable text was found on this page.",
            IssueMessage(Kind::kNoText, u"", u"German"));
  EXPECT_EQ(u"The translation failed.",
            IssueMessage(Kind::kFailed, u"", u""));
}

TEST(TranslateStringsTest, AMissingLanguageNameLeavesNoGap) {
  base::test::ScopedRestoreICUDefaultLocale restore("en");

  EXPECT_EQ(u"This page is already in the target language.",
            IssueMessage(Kind::kSameLanguage, u"", u""));
  EXPECT_EQ(u"macOS cannot translate this page.",
            IssueMessage(Kind::kUnsupportedLanguages, u"", u"German"));
  EXPECT_EQ(u"No language pack for these languages is installed on this Mac. "
            u"macOS downloads it in System Settings › General › Language & "
            u"Region › Translation Languages.",
            IssueMessage(Kind::kLanguagePackMissing, u"Japanese", u""));
}

}  // namespace
}  // namespace ahoi::translate
