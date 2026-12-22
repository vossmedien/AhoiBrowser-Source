// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_quick_answers.h"

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

TEST(CommandBarQuickAnswersTest, CalculatorRowCarriesTheResult) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarQuickAnswer(u" 2+2*3 = ", {.german_labels = true});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->kind, CommandBarSuggestionKind::kCalculatorResult);
  EXPECT_EQ(row->title, u"8");
  EXPECT_EQ(row->subtitle, u"2+2*3 =");
  EXPECT_EQ(row->secondary_text, u"Kopieren");
  EXPECT_TRUE(row->is_default);
  EXPECT_FALSE(row->destination_url.has_value());

  EXPECT_EQ(BuildCommandBarQuickAnswer(u"(2+2)*3", {})->secondary_text,
            u"Copy");
}

TEST(CommandBarQuickAnswersTest, UnitConversionLeadsWithACopyableResult) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarQuickAnswer(u"15 km in meilen", {.german_labels = true});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->kind, CommandBarSuggestionKind::kCalculatorResult);
  EXPECT_EQ(row->title, u"9.32 mi");
  EXPECT_EQ(row->subtitle, u"15 km = 9.32 mi");
  EXPECT_EQ(row->secondary_text, u"Kopieren");
}

TEST(CommandBarQuickAnswersTest, ShortcutRowOpensTheHttpsAddress) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarQuickAnswer(u"Sheet.new", {});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->kind, CommandBarSuggestionKind::kNewDocument);
  EXPECT_EQ(row->title, u"New Google Sheet");
  EXPECT_EQ(row->subtitle, u"sheet.new");
  EXPECT_EQ(row->secondary_text, u"Shortcut");
  EXPECT_EQ(row->destination_url, GURL("https://sheet.new/"));
  EXPECT_TRUE(row->is_default);

  const std::optional<CommandBarSuggestion> german =
      BuildCommandBarQuickAnswer(u"slides.new", {.german_labels = true});
  ASSERT_TRUE(german.has_value());
  EXPECT_EQ(german->title, u"Neue Google-Präsentation");
  EXPECT_EQ(german->secondary_text, u"Kürzel");
}

TEST(CommandBarQuickAnswersTest, SwitchesTurnEachAnswerOff) {
  EXPECT_FALSE(
      BuildCommandBarQuickAnswer(u"2+2*3", {.calculator_enabled = false})
          .has_value());
  EXPECT_FALSE(BuildCommandBarQuickAnswer(
                   u"doc.new", {.new_document_shortcuts_enabled = false})
                   .has_value());
  // One switch leaves the other answer alone.
  EXPECT_TRUE(BuildCommandBarQuickAnswer(
                  u"2+2*3", {.new_document_shortcuts_enabled = false})
                  .has_value());
  EXPECT_TRUE(
      BuildCommandBarQuickAnswer(u"doc.new", {.calculator_enabled = false})
          .has_value());
}

TEST(CommandBarQuickAnswersTest, OrdinaryInputHasNoAnswer) {
  for (const std::u16string_view input :
       {u"", u"42", u"2+", u"1/0", u"wetter hamburg", u"example.test",
        u"unknown.new"}) {
    EXPECT_FALSE(BuildCommandBarQuickAnswer(input, {}).has_value());
  }
}

TEST(CommandBarQuickAnswersTest, AnswerLeadsAndIsTheOnlyDefault) {
  std::vector<CommandBarSuggestion> rows = {
      {.kind = CommandBarSuggestionKind::kLocalItem, .title = u"Tab"},
      {.kind = CommandBarSuggestionKind::kInputFallback,
       .title = u"2+2*3",
       .is_default = true},
  };
  rows = AddCommandBarQuickAnswer(BuildCommandBarQuickAnswer(u"2+2*3", {}),
                                  std::move(rows));
  ASSERT_EQ(rows.size(), 3u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kCalculatorResult);
  EXPECT_TRUE(rows[0].is_default);
  EXPECT_FALSE(rows[1].is_default);
  // The search for the typed text stays reachable below the result.
  EXPECT_EQ(rows[2].kind, CommandBarSuggestionKind::kInputFallback);
  EXPECT_FALSE(rows[2].is_default);
}

TEST(CommandBarQuickAnswersTest, ShortcutReplacesTheTypedAddressRow) {
  std::vector<CommandBarSuggestion> rows = {
      {.kind = CommandBarSuggestionKind::kInputFallback,
       .title = u"doc.new",
       .destination_url = GURL("https://doc.new/"),
       .is_default = true},
      {.kind = CommandBarSuggestionKind::kLocalItem,
       .title = u"History",
       .destination_url = GURL("https://docs.example.test/")},
  };
  rows = AddCommandBarQuickAnswer(BuildCommandBarQuickAnswer(u"doc.new", {}),
                                  std::move(rows));
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kNewDocument);
  EXPECT_TRUE(rows[0].is_default);
  EXPECT_EQ(rows[1].title, u"History");
}

TEST(CommandBarQuickAnswersTest, WithoutAnAnswerTheRowsStayUntouched) {
  const std::vector<CommandBarSuggestion> rows = {
      {.kind = CommandBarSuggestionKind::kInputFallback,
       .title = u"wetter",
       .is_default = true},
  };
  EXPECT_EQ(AddCommandBarQuickAnswer(std::nullopt, rows), rows);
}

}  // namespace
}  // namespace ahoi
