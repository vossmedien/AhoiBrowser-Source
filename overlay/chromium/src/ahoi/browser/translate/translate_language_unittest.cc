// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_language.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

TEST(TranslateLanguageTest, ReducesATagToItsLanguage) {
  EXPECT_EQ("en", TranslationLanguage("en"));
  EXPECT_EQ("en", TranslationLanguage("en-US"));
  EXPECT_EQ("de", TranslationLanguage("de_DE"));
  EXPECT_EQ("pt", TranslationLanguage("PT-br"));
  EXPECT_EQ("fil", TranslationLanguage("fil-PH"));
}

TEST(TranslateLanguageTest, ChineseKeepsItsScript) {
  EXPECT_EQ("zh-Hans", TranslationLanguage("zh"));
  EXPECT_EQ("zh-Hans", TranslationLanguage("zh-CN"));
  EXPECT_EQ("zh-Hans", TranslationLanguage("zh-Hans-HK"));
  EXPECT_EQ("zh-Hant", TranslationLanguage("zh-TW"));
  EXPECT_EQ("zh-Hant", TranslationLanguage("zh_HK"));
  EXPECT_EQ("zh-Hant", TranslationLanguage("zh-Hant"));
  EXPECT_EQ("zh-Hant", TranslationLanguage("ZH-hant-cn"));
}

TEST(TranslateLanguageTest, RejectsWhatIsNoLanguageTag) {
  EXPECT_EQ("", TranslationLanguage(""));
  EXPECT_EQ("", TranslationLanguage("x"));
  EXPECT_EQ("", TranslationLanguage("english"));
  EXPECT_EQ("", TranslationLanguage("und"));
  EXPECT_EQ("", TranslationLanguage("zxx-Latn"));
  EXPECT_EQ("", TranslationLanguage("e1-US"));
  EXPECT_EQ("", TranslationLanguage("-de"));
}

TEST(TranslateLanguageTest, ComparesTranslationLanguages) {
  EXPECT_TRUE(SameLanguage("de", "de-AT"));
  EXPECT_TRUE(SameLanguage("EN_gb", "en-US"));
  EXPECT_TRUE(SameLanguage("zh-CN", "zh-Hans"));
  EXPECT_FALSE(SameLanguage("zh-TW", "zh-CN"));
  EXPECT_FALSE(SameLanguage("en", "de"));
  EXPECT_FALSE(SameLanguage("", ""));
  EXPECT_FALSE(SameLanguage("de", ""));
}

}  // namespace
}  // namespace ahoi::translate
