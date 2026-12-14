// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/chromium/chromium_profile_reader.h"

#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/utf_string_conversions.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::importer::chromium {

namespace {

// Anonymized Bookmarks file in Chromium's on-disk format.
constexpr char kBookmarks[] = R"json({
  "checksum": "00000000000000000000000000000000",
  "roots": {
    "bookmark_bar": {
      "children": [
        {"date_added": "13300000000000000", "guid": "g1", "id": "5",
         "name": "Example news", "type": "url",
         "url": "https://news.example.test/"},
        {"children": [
           {"date_added": "13300000000000001", "id": "7", "name": "Docs",
            "type": "url", "url": "https://docs.example.test/start"},
           {"id": "8", "name": "Bookmarklet", "type": "url",
            "url": "javascript:alert(1)"}
         ],
         "date_added": "13300000000000002", "id": "6", "name": "Work",
         "type": "folder"},
        {"children": [], "id": "9", "name": "Empty", "type": "folder"}
      ],
      "date_added": "13300000000000000", "id": "1",
      "name": "Bookmarks bar", "type": "folder"
    },
    "other": {
      "children": [
        {"id": "10", "name": "Recipe", "type": "url",
         "url": "https://food.example.test/soup"}
      ],
      "id": "2", "name": "Other bookmarks", "type": "folder"
    },
    "synced": {
      "children": [
        {"id": "11", "name": "Phone page", "type": "url",
         "url": "https://mobile.example.test/"}
      ],
      "id": "3", "name": "Mobile bookmarks", "type": "folder"
    }
  },
  "version": 1
})json";

TEST(ChromiumProfileReaderTest, ParsesBookmarksIntoProfileWriterShape) {
  const std::vector<user_data_importer::ImportedBookmarkEntry> entries =
      internal::ParseChromiumBookmarks(kBookmarks);

  ASSERT_EQ(5u, entries.size());
  EXPECT_TRUE(entries[0].in_toolbar);
  EXPECT_FALSE(entries[0].is_folder);
  EXPECT_EQ(GURL("https://news.example.test/"), entries[0].url);
  EXPECT_EQ(std::vector<std::u16string>({u"Bookmarks bar"}), entries[0].path);
  EXPECT_EQ(u"Example news", entries[0].title);
  EXPECT_FALSE(entries[0].creation_time.is_null());

  EXPECT_EQ(std::vector<std::u16string>({u"Bookmarks bar", u"Work"}),
            entries[1].path);
  EXPECT_EQ(u"Docs", entries[1].title);

  // The bookmarklet is skipped; the empty folder is kept as a folder entry.
  EXPECT_TRUE(entries[2].is_folder);
  EXPECT_EQ(u"Empty", entries[2].title);

  EXPECT_FALSE(entries[3].in_toolbar);
  EXPECT_TRUE(entries[3].path.empty());
  EXPECT_EQ(u"Recipe", entries[3].title);

  EXPECT_FALSE(entries[4].in_toolbar);
  EXPECT_EQ(std::vector<std::u16string>({u"Mobile bookmarks"}),
            entries[4].path);
}

TEST(ChromiumProfileReaderTest, RejectsDamagedBookmarks) {
  EXPECT_TRUE(internal::ParseChromiumBookmarks("{").empty());
  EXPECT_TRUE(internal::ParseChromiumBookmarks("[]").empty());
  EXPECT_TRUE(internal::ParseChromiumBookmarks(R"({"roots": 5})").empty());
}

TEST(ChromiumProfileReaderTest, ReadsVisibleHistoryFromCopyNewestFirst) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  const base::FilePath history = profile.GetPath().Append("History");
  {
    sql::Database database(sql::DatabaseOptions(), "Test");
    ASSERT_TRUE(database.Open(history));
    ASSERT_TRUE(database.Execute(
        "CREATE TABLE urls(id INTEGER PRIMARY KEY, url LONGVARCHAR, "
        "title LONGVARCHAR, visit_count INTEGER, typed_count INTEGER, "
        "last_visit_time INTEGER, hidden INTEGER)"));
    ASSERT_TRUE(database.Execute(
        "INSERT INTO urls VALUES "
        "(1, 'https://old.example.test/', 'Old', 2, 0, 13300000000000000, 0),"
        "(2, 'https://new.example.test/', 'New', 5, 1, 13390000000000000, 0),"
        "(3, 'https://frame.example.test/', 'Frame', 1, 0, 13350000000000000,"
        " 1),"
        "(4, 'chrome://settings/', 'Settings', 1, 0, 13360000000000000, 0)"));
  }
  const std::string before = [&] {
    std::string bytes;
    EXPECT_TRUE(base::ReadFileToString(history, &bytes));
    return bytes;
  }();

  const std::vector<user_data_importer::ImporterURLRow> rows =
      ReadChromiumHistory(profile.GetPath());

  ASSERT_EQ(2u, rows.size());
  EXPECT_EQ(GURL("https://new.example.test/"), rows[0].url);
  EXPECT_EQ(u"New", rows[0].title);
  EXPECT_EQ(5, rows[0].visit_count);
  EXPECT_EQ(1, rows[0].typed_count);
  EXPECT_EQ(GURL("https://old.example.test/"), rows[1].url);
  std::string after;
  ASSERT_TRUE(base::ReadFileToString(history, &after));
  EXPECT_EQ(before, after);
}

TEST(ChromiumProfileReaderTest, ReadsLocalAndAccountBookmarks) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  ASSERT_TRUE(base::WriteFile(profile.GetPath().Append("Bookmarks"),
                              R"({"roots": {"bookmark_bar": {"name": "Bar",
                                  "children": [{"type": "url", "name": "L",
                                  "url": "https://local.example.test/"}]}}})"));
  ASSERT_TRUE(base::WriteFile(profile.GetPath().Append("AccountBookmarks"),
                              R"({"roots": {"other": {"name": "Other",
                                  "children": [{"type": "url", "name": "A",
                                  "url": "https://account.example.test/"}]}}})"));

  const std::vector<user_data_importer::ImportedBookmarkEntry> entries =
      ReadChromiumBookmarks(profile.GetPath());

  ASSERT_EQ(2u, entries.size());
  EXPECT_EQ(u"L", entries[0].title);
  EXPECT_EQ(u"A", entries[1].title);
}

// In WAL mode recent committed visits exist only in History-wal while the
// source browser keeps its connection open.
TEST(ChromiumProfileReaderTest, ReadsVisitsThatOnlyExistInTheWal) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  sql::Database source(sql::DatabaseOptions().set_wal_mode(true), "Test");
  ASSERT_TRUE(source.Open(profile.GetPath().Append("History")));
  ASSERT_TRUE(source.Execute(
      "CREATE TABLE urls(id INTEGER PRIMARY KEY, url LONGVARCHAR, "
      "title LONGVARCHAR, visit_count INTEGER, typed_count INTEGER, "
      "last_visit_time INTEGER, hidden INTEGER)"));
  ASSERT_TRUE(source.Execute(
      "INSERT INTO urls VALUES "
      "(1, 'https://wal.example.test/', 'Wal', 1, 0, 13390000000000000, 0)"));
  ASSERT_TRUE(base::PathExists(profile.GetPath().Append("History-wal")));

  const std::vector<user_data_importer::ImporterURLRow> rows =
      ReadChromiumHistory(profile.GetPath());

  ASSERT_EQ(1u, rows.size());
  EXPECT_EQ(GURL("https://wal.example.test/"), rows[0].url);
}

TEST(ChromiumProfileReaderTest, MissingFilesYieldNothing) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  EXPECT_TRUE(ReadChromiumBookmarks(profile.GetPath()).empty());
  EXPECT_TRUE(ReadChromiumHistory(profile.GetPath()).empty());
}

}  // namespace

}  // namespace ahoi::importer::chromium
