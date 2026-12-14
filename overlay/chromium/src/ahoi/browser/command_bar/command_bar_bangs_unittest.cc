// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_bangs.h"

#include <optional>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

TEST(CommandBarBangsTest, LeadingBangSearchesTheSite) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarBangRow(u"!yt  ostsee wellen ", {});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->kind, CommandBarSuggestionKind::kBang);
  EXPECT_EQ(row->title, u"ostsee wellen");
  EXPECT_EQ(row->subtitle, u"Search YouTube");
  EXPECT_EQ(row->secondary_text, u"!yt");
  EXPECT_EQ(row->destination_url,
            GURL("https://www.youtube.com/results?search_query=ostsee+wellen"));
  EXPECT_TRUE(row->is_default);
}

TEST(CommandBarBangsTest, TrailingBangAndCaseAreAccepted) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarBangRow(u"C++ & Rust !GH", {});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->destination_url,
            GURL("https://github.com/search?q=C%2B%2B+%26+Rust"));
  EXPECT_EQ(row->secondary_text, u"!gh");
}

TEST(CommandBarBangsTest, GermanUiUsesGermanWikipediaAndLabels) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarBangRow(u"!w Kieler Woche", {.german_labels = true});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->destination_url,
            GURL("https://de.wikipedia.org/w/index.php?search=Kieler+Woche"));
  EXPECT_EQ(row->subtitle, u"Auf Wikipedia suchen");

  EXPECT_EQ(BuildCommandBarBangRow(u"!w Kiel", {})->destination_url,
            GURL("https://en.wikipedia.org/w/index.php?search=Kiel"));
}

TEST(CommandBarBangsTest, BangWithoutWordsOpensTheSite) {
  const std::optional<CommandBarSuggestion> row =
      BuildCommandBarBangRow(u"!osm", {.german_labels = true});
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->title, u"OpenStreetMap");
  EXPECT_EQ(row->subtitle, u"OpenStreetMap öffnen");
  EXPECT_EQ(row->destination_url, GURL("https://www.openstreetmap.org/"));
}

TEST(CommandBarBangsTest, UnknownBangsAndOtherTextStayOrdinaryText) {
  EXPECT_FALSE(BuildCommandBarBangRow(u"!nope ostsee", {}).has_value());
  EXPECT_FALSE(BuildCommandBarBangRow(u"ostsee", {}).has_value());
  EXPECT_FALSE(BuildCommandBarBangRow(u"!", {}).has_value());
  EXPECT_FALSE(BuildCommandBarBangRow(u"! w ostsee", {}).has_value());
  EXPECT_FALSE(BuildCommandBarBangRow(u"!w-x ostsee", {}).has_value());
  // A bang in the middle is part of the words.
  EXPECT_FALSE(BuildCommandBarBangRow(u"ostsee !w wellen", {}).has_value());
  EXPECT_FALSE(BuildCommandBarBangRow(u"   ", {}).has_value());
}

TEST(CommandBarBangsTest, SwitchedOffNoBangResolves) {
  EXPECT_FALSE(
      BuildCommandBarBangRow(u"!w ostsee", {.enabled = false}).has_value());
}

TEST(CommandBarBangsTest, BangSyntaxIsRecognizedBeforeItResolves) {
  EXPECT_TRUE(LooksLikeCommandBarBang(u"!"));
  EXPECT_TRUE(LooksLikeCommandBarBang(u"!wi"));
  EXPECT_TRUE(LooksLikeCommandBarBang(u"!nope ostsee"));
  EXPECT_TRUE(LooksLikeCommandBarBang(u"ostsee !g"));
  EXPECT_FALSE(LooksLikeCommandBarBang(u"ostsee"));
  EXPECT_FALSE(LooksLikeCommandBarBang(u"hallo! welt"));
  EXPECT_FALSE(LooksLikeCommandBarBang(u""));
}

}  // namespace
}  // namespace ahoi
