// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_bookmark_rows.h"

#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "ahoi/browser/navigation/command_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

CommandBarSuggestion LocalRow(CommandItemType type,
                              const char16_t* title,
                              const char* url) {
  CommandItem item;
  item.type = type;
  item.title = title;
  item.url = GURL(url);
  return {.kind = CommandBarSuggestionKind::kLocalItem,
          .title = title,
          .item = item,
          .destination_url = GURL(url)};
}

CommandBarSuggestion Bookmark(const char16_t* title, const char* url) {
  return BuildBookmarkRows({{title, GURL(url)}}, false, 1u).front();
}

TEST(CommandBarBookmarkRowsTest, RowsAreHttpBookmarksWithTheirKind) {
  const std::vector<CommandBarSuggestion> rows = BuildBookmarkRows(
      {{u" Ahoi Docs ", GURL("https://www.ahoi.example/docs")},
       {u"", GURL("http://plain.example/")},
       {u"Duplicate", GURL("https://www.ahoi.example/docs")},
       {u"Script", GURL("javascript:alert(1)")},
       {u"Secret", GURL("https://user:pw@secret.example/")},
       {u"Local", GURL("file:///Users/me/notes.txt")}},
      /*german_labels=*/true, /*max_rows=*/5u);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kBookmark);
  EXPECT_EQ(rows[0].title, u"Ahoi Docs");
  EXPECT_EQ(rows[0].subtitle, u"ahoi.example");
  EXPECT_EQ(rows[0].secondary_text, u"Lesezeichen");
  EXPECT_EQ(rows[0].destination_url, GURL("https://www.ahoi.example/docs"));
  EXPECT_FALSE(rows[0].is_default);
  EXPECT_EQ(rows[1].title, u"plain.example");

  EXPECT_EQ(BuildBookmarkRows({{u"A", GURL("https://a.example/")},
                               {u"B", GURL("https://b.example/")}},
                              false, 1u)
                .size(),
            1u);
  EXPECT_EQ(Bookmark(u"A", "https://a.example/").secondary_text, u"Bookmark");
}

TEST(CommandBarBookmarkRowsTest, BookmarkReplacesHistoryOfTheSameAddress) {
  const std::vector<CommandBarSuggestion> rows = MergeBookmarkRows(
      {LocalRow(CommandItemType::kOpenTab, u"Tab", "https://tab.example/"),
       LocalRow(CommandItemType::kHistory, u"Old", "https://ahoi.example/")},
      {Bookmark(u"Ahoi", "https://ahoi.example/")}, 5u);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].title, u"Tab");
  EXPECT_EQ(rows[1].kind, CommandBarSuggestionKind::kBookmark);
  EXPECT_EQ(rows[1].title, u"Ahoi");
}

TEST(CommandBarBookmarkRowsTest, OpenTabsStayAndNewBookmarksPrecedeHistory) {
  const std::vector<CommandBarSuggestion> rows = MergeBookmarkRows(
      {LocalRow(CommandItemType::kOpenTab, u"Tab", "https://tab.example/"),
       LocalRow(CommandItemType::kHistory, u"Old", "https://old.example/")},
      {Bookmark(u"Same", "https://tab.example/"),
       Bookmark(u"New", "https://new.example/")},
      5u);
  ASSERT_EQ(rows.size(), 3u);
  EXPECT_EQ(rows[0].title, u"Tab");
  EXPECT_EQ(rows[1].title, u"New");
  EXPECT_EQ(rows[2].title, u"Old");
}

TEST(CommandBarBookmarkRowsTest, MergeKeepsTheRowLimit) {
  const std::vector<CommandBarSuggestion> rows = MergeBookmarkRows(
      {LocalRow(CommandItemType::kHistory, u"One", "https://one.example/"),
       LocalRow(CommandItemType::kHistory, u"Two", "https://two.example/")},
      {Bookmark(u"New", "https://new.example/")}, 2u);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].title, u"New");
  EXPECT_EQ(rows[1].title, u"One");

  // Without history rows new bookmarks follow the other local rows.
  const std::vector<CommandBarSuggestion> commands = MergeBookmarkRows(
      {LocalRow(CommandItemType::kSavedPage, u"Saved", "https://s.example/")},
      {Bookmark(u"New", "https://new.example/")}, 5u);
  ASSERT_EQ(commands.size(), 2u);
  EXPECT_EQ(commands[1].title, u"New");
}

}  // namespace
}  // namespace ahoi
