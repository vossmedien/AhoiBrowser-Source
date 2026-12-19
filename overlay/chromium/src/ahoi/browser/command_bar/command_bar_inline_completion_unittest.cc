// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_inline_completion.h"

#include <string>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "ahoi/browser/navigation/command_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

CommandBarSuggestion LocalRow(CommandItemType type, const char* url) {
  CommandItem item;
  item.type = type;
  item.url = GURL(url);
  return {.kind = CommandBarSuggestionKind::kLocalItem,
          .item = item,
          .destination_url = GURL(url)};
}

CommandBarSuggestion BookmarkRow(const char* url) {
  return {.kind = CommandBarSuggestionKind::kBookmark,
          .destination_url = GURL(url)};
}

TEST(CommandBarInlineCompletionTest, ReturnOpensHomeAndTabKeepsSubpage) {
  const auto deep = LocalRow(CommandItemType::kHistory,
                             "https://www.vossmedien.de/leistungen?q=a#web");
  const auto other = BookmarkRow("https://example.org/vossm");
  for (const auto* input : {u"vossm", u"VOSM", u"Voss"}) {
    std::vector<CommandBarSuggestion> rows = {
        {.kind = CommandBarSuggestionKind::kWebNavigation,
         .destination_url = GURL("https://elsewhere.test/"),
         .is_default = true},
        other, deep};
    PreferKnownSiteHome(input, true, rows);
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_TRUE(rows[0].is_default);
    EXPECT_EQ(rows[0].destination_url, GURL("https://www.vossmedien.de/"));
    EXPECT_EQ(rows[0].secondary_text, u"Startseite");
    EXPECT_EQ(rows[1], deep);
    EXPECT_FALSE(rows[2].is_default);
  }
}

TEST(CommandBarInlineCompletionTest, KeepsAChosenLocalCommand) {
  CommandItem downloads;
  downloads.type = CommandItemType::kBrowserCommand;
  downloads.title = u"Downloads";
  std::vector<CommandBarSuggestion> rows = {
      {.item = downloads, .is_default = true},
      BookmarkRow("https://downloads.example/docs")};
  const auto expected = rows;
  PreferKnownSiteHome(u"down", false, rows);
  EXPECT_EQ(rows, expected);
}

TEST(CommandBarInlineCompletionTest, RetainsOriginAndReusesLocalHome) {
  const auto page = BookmarkRow("http://docs.example.org:8000/read");
  auto home =
      LocalRow(CommandItemType::kOpenTab, "http://docs.example.org:8000/");
  std::vector<CommandBarSuggestion> rows = {page, home};
  PreferKnownSiteHome(u"docs", false, rows);
  ASSERT_EQ(rows.size(), 2u);
  home.is_default = true;
  EXPECT_EQ(rows[0], home);
  EXPECT_EQ(rows[1], page);
  rows = {home, BookmarkRow("https://elsewhere.test/"), page};
  PreferKnownSiteHome(u"docs", false, rows);
  ASSERT_EQ(rows.size(), 3u);
  EXPECT_EQ(rows[0], home);
  EXPECT_EQ(rows[1], page);
}

TEST(CommandBarInlineCompletionTest, NoInferredHomeForExplicitOrAmbiguousInput) {
  const std::vector<CommandBarSuggestion> original = {
      BookmarkRow("https://vossmedien.de/news"),
      BookmarkRow("https://vossmarketing.example/info"),
      BookmarkRow("https://user:pass@private.example/hidden")};
  for (const auto* input : {u"", u"vosm", u"@history voss", u"!voss",
                            u"voss medien", u"vossmedien.de/news",
                            u"voss?test", u"private", u"news"}) {
    auto rows = original;
    PreferKnownSiteHome(input, false, rows);
    EXPECT_EQ(rows, original);
  }
  auto rows = original;
  rows.push_back({.kind = CommandBarSuggestionKind::kInputFallback,
                  .destination_url = GURL("https://voss.de/")});
  const auto expected = rows;
  PreferKnownSiteHome(u"voss", false, rows);
  EXPECT_EQ(rows, expected);
}

TEST(CommandBarInlineCompletionTest, CompletesTheHostOfTheFirstLocalMatch) {
  const std::vector<CommandBarSuggestion> rows = {
      LocalRow(CommandItemType::kHistory, "https://www.github.com/anthropics"),
      LocalRow(CommandItemType::kOpenTab, "https://gitlab.com/")};
  // "www." and the path stay out until they are typed.
  EXPECT_EQ(ComputeInlineCompletion(u"git", rows), u"hub.com");
  EXPECT_EQ(ComputeInlineCompletion(u"GIT", rows), u"hub.com");
  EXPECT_EQ(ComputeInlineCompletion(u"www.git", rows), u"hub.com");
  EXPECT_EQ(ComputeInlineCompletion(u"gitl", rows), u"ab.com");
  EXPECT_EQ(ComputeInlineCompletion(u"https://git", rows), u"hub.com");
  EXPECT_EQ(ComputeInlineCompletion(u"http://git", rows), u"");
}

TEST(CommandBarInlineCompletionTest, CompletesThePathOnceTypedPastTheHost) {
  const std::vector<CommandBarSuggestion> rows = {
      BookmarkRow("https://github.com/anthropics/?tab=repositories")};
  EXPECT_EQ(ComputeInlineCompletion(u"github.com/a", rows),
            u"nthropics/?tab=repositories");
  EXPECT_EQ(ComputeInlineCompletion(u"github.com", rows), u"");

  const std::vector<CommandBarSuggestion> folder = {
      BookmarkRow("https://example.com/docs/")};
  // The trailing slash of a folder address is not part of the completion.
  EXPECT_EQ(ComputeInlineCompletion(u"example.com/d", folder), u"ocs");
}

TEST(CommandBarInlineCompletionTest, OnlyLocalAddressesComplete) {
  CommandBarSuggestion fallback = {
      .kind = CommandBarSuggestionKind::kInputFallback,
      .destination_url = GURL("https://typed.example/")};
  CommandBarSuggestion web = {.kind = CommandBarSuggestionKind::kWebNavigation,
                              .destination_url = GURL("https://web.example/")};
  const std::vector<CommandBarSuggestion> rows = {
      fallback, web,
      LocalRow(CommandItemType::kBrowserCommand, "https://command.example/"),
      LocalRow(CommandItemType::kHistory, "file:///Users/me/notes.txt"),
      LocalRow(CommandItemType::kHistory, "https://user:pw@secret.example/")};
  EXPECT_EQ(ComputeInlineCompletion(u"ty", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"we", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"co", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"se", rows), u"");
}

TEST(CommandBarInlineCompletionTest, WordsBangsAndScopesNeverComplete) {
  const std::vector<CommandBarSuggestion> rows = {
      LocalRow(CommandItemType::kSavedPage, "https://wikipedia.org/")};
  EXPECT_EQ(ComputeInlineCompletion(u"wiki", rows), u"pedia.org");
  EXPECT_EQ(ComputeInlineCompletion(u"wiki ", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"!wiki", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u">wiki", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"@wiki", rows), u"");
  EXPECT_EQ(ComputeInlineCompletion(u"", rows), u"");
}

TEST(CommandBarInlineCompletionTest, OnlyATypedCharacterOffersACompletion) {
  EXPECT_TRUE(ShouldOfferInlineCompletion(u"gi", u"git", true));
  // Backspace on a shown completion leaves the typed text: no new offer.
  EXPECT_FALSE(ShouldOfferInlineCompletion(u"git", u"git", true));
  EXPECT_FALSE(ShouldOfferInlineCompletion(u"git", u"gi", true));
  // Paste, an edit in the middle and a caret away from the end.
  EXPECT_FALSE(ShouldOfferInlineCompletion(u"g", u"github", true));
  EXPECT_FALSE(ShouldOfferInlineCompletion(u"gt", u"git", true));
  EXPECT_FALSE(ShouldOfferInlineCompletion(u"gi", u"git", false));
}

TEST(CommandBarInlineCompletionTest, TypedTextIsTheTextWithoutCompletion) {
  EXPECT_EQ(TextWithoutInlineCompletion(u"github.com", u"hub.com"), u"git");
  EXPECT_EQ(TextWithoutInlineCompletion(u"git", u"hub.com"), u"git");
  EXPECT_EQ(TextWithoutInlineCompletion(u"git", u""), u"git");
}

}  // namespace
}  // namespace ahoi
