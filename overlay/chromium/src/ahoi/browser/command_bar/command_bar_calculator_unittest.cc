// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_calculator.h"

#include <optional>
#include <string>
#include <string_view>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

std::u16string Calculate(std::u16string_view input) {
  return EvaluateCalculatorInput(input).value_or(u"<none>");
}

TEST(CommandBarCalculatorTest, MultiplicationBindsTighterThanAddition) {
  EXPECT_EQ(Calculate(u"2+2*3"), u"8");
  EXPECT_EQ(Calculate(u"2*3+2"), u"8");
  EXPECT_EQ(Calculate(u"10-4/2"), u"8");
  EXPECT_EQ(Calculate(u"10 - 2 - 3"), u"5");
  EXPECT_EQ(Calculate(u"100/10/5"), u"2");
}

TEST(CommandBarCalculatorTest, ParenthesesOverridePrecedence) {
  EXPECT_EQ(Calculate(u"(2+2)*3"), u"12");
  EXPECT_EQ(Calculate(u"2*(3+(4-1))"), u"12");
  EXPECT_EQ(Calculate(u"((1+2))*((3))"), u"9");
  EXPECT_EQ(Calculate(u"-(2+3)*2"), u"-10");
}

TEST(CommandBarCalculatorTest, DecimalsWithPointOrComma) {
  EXPECT_EQ(Calculate(u"1.5+2.25"), u"3.75");
  EXPECT_EQ(Calculate(u"0.1+0.2"), u"0.3");
  EXPECT_EQ(Calculate(u".5*4"), u"2");
  EXPECT_EQ(Calculate(u"10/4"), u"2.5");
  EXPECT_EQ(Calculate(u"1/3"), u"0.3333333333");
  EXPECT_EQ(Calculate(u"2/3"), u"0.6666666667");
  EXPECT_EQ(Calculate(u"19.99*3"), u"59.97");
  // A decimal comma in the input comes back in the result.
  EXPECT_EQ(Calculate(u"1,5+2"), u"3,5");
  EXPECT_EQ(Calculate(u"19,99 * 3"), u"59,97");
}

TEST(CommandBarCalculatorTest, SignsSpacesAndTypographicOperators) {
  EXPECT_EQ(Calculate(u"  7 * 6  "), u"42");
  EXPECT_EQ(Calculate(u"-3+5"), u"2");
  EXPECT_EQ(Calculate(u"3-5"), u"-2");
  EXPECT_EQ(Calculate(u"2*-3"), u"-6");
  EXPECT_EQ(Calculate(u"2--3"), u"5");
  EXPECT_EQ(Calculate(u"6 × 7"), u"42");
  EXPECT_EQ(Calculate(u"84 ÷ 2"), u"42");
  EXPECT_EQ(Calculate(u"50 − 8"), u"42");
  EXPECT_EQ(Calculate(u"2+2="), u"4");
  EXPECT_EQ(Calculate(u"0*-1"), u"0");
  EXPECT_EQ(Calculate(u"1-1"), u"0");
  EXPECT_EQ(Calculate(u"999999999*999999"), u"999998999000001");
}

TEST(CommandBarCalculatorTest, InvalidInputHasNoResult) {
  for (const std::u16string_view input : {
           u"",
           u"   ",
           u"42",
           u"-42",
           u"(42)",
           u"3.14",
           u"=",
           u"2+",
           u"+",
           u"*3",
           u"2+*3",
           u"2**3",
           u"(2+3",
           u"2+3)",
           u"()",
           u"2 3",
           u"2(3)",
           u"1.2.3+1",
           u"1.000,5+1",
           u"1.+2",
           u"1/0",
           u"1/(2-2)",
           u"2^3",
           u"2+x",
           u"abc",
           u"doc.new",
           u"https://example.test/1+2",
           u"1e3+1",
           u"2+2==",
           u"=2+2",
           u"1234567890123456+1",
           u"999999999999999*999999999999999",
           // An intermediate value beyond the exact range, although the
           // final result would be small again.
           u"999999999999999*100+1-999999999999999*100",
       }) {
    EXPECT_FALSE(EvaluateCalculatorInput(input).has_value())
        << std::string(input.begin(), input.end());
  }
}

TEST(CommandBarCalculatorTest, DeepNestingAndLongInputAreRejected) {
  std::u16string nested(40u, u'(');
  nested += u"1+1";
  nested.append(40u, u')');
  EXPECT_FALSE(EvaluateCalculatorInput(nested).has_value());

  std::u16string long_input = u"1";
  while (long_input.size() <= 128u) {
    long_input += u"+1";
  }
  EXPECT_FALSE(EvaluateCalculatorInput(long_input).has_value());
}

TEST(CommandBarCalculatorTest, DocumentedShortcutsResolve) {
  for (const std::u16string_view shortcut : {
           u"doc.new",   u"docs.new",  u"sheet.new",  u"sheets.new",
           u"slide.new", u"slides.new", u"form.new",  u"forms.new",
           u"site.new",  u"sites.new", u"cal.new",    u"meet.new",
           u"note.new",  u"keep.new",  u"repo.new",   u"gist.new",
           u"word.new",  u"excel.new", u"powerpoint.new",
           u"figma.new", u"design.new", u"notion.new", u"pen.new",
       }) {
    const std::optional<NewDocumentShortcut> resolved =
        ResolveNewDocumentShortcut(shortcut);
    ASSERT_TRUE(resolved.has_value())
        << std::string(shortcut.begin(), shortcut.end());
    EXPECT_EQ(std::u16string(resolved->shortcut.begin(),
                             resolved->shortcut.end()),
              shortcut);
    EXPECT_FALSE(resolved->german_title.empty());
    EXPECT_FALSE(resolved->english_title.empty());
  }
}

TEST(CommandBarCalculatorTest, ShortcutAcceptsSchemeSlashCaseAndSpaces) {
  for (const std::u16string_view input :
       {u"doc.new", u" Doc.New ", u"DOC.NEW/", u"https://doc.new",
        u"https://doc.new/", u"http://doc.new/", u"HTTPS://DOC.NEW"}) {
    const std::optional<NewDocumentShortcut> resolved =
        ResolveNewDocumentShortcut(input);
    ASSERT_TRUE(resolved.has_value())
        << std::string(input.begin(), input.end());
    EXPECT_EQ(resolved->shortcut, "doc.new");
    EXPECT_EQ(resolved->english_title, u"New Google Doc");
    EXPECT_EQ(resolved->german_title, u"Neues Google-Dokument");
  }
}

TEST(CommandBarCalculatorTest, OtherInputIsNoShortcut) {
  for (const std::u16string_view input :
       {u"", u"new", u".new", u"unknown.new", u"doc.new/path",
        u"doc.new?x=1", u"www.doc.new", u"doc.news", u"doc new",
        u"ftp://doc.new", u"doc.new//", u"döc.new",
        u"https://https://doc.new"}) {
    EXPECT_FALSE(ResolveNewDocumentShortcut(input).has_value())
        << std::string(input.begin(), input.end());
  }
}

}  // namespace
}  // namespace ahoi
