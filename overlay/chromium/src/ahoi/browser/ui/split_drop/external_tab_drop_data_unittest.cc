// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"

#include <string>
#include <vector>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "base/strings/string_number_conversions.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/dragdrop/os_exchange_data.h"

namespace ahoi::drag {
namespace {

using Element = bookmarks::BookmarkNodeData::Element;

Element UrlElement(const std::string& url, const std::u16string& title) {
  Element element;
  element.is_url = true;
  element.url = GURL(url);
  element.title = title;
  return element;
}

Element FolderElement(const std::u16string& title,
                      std::vector<Element> children) {
  Element element;
  element.is_url = false;
  element.title = title;
  element.children = std::move(children);
  return element;
}

TEST(ExternalTabDropDataTest, PagesMayOnlyOpenWebLinks) {
  EXPECT_TRUE(IsOpenableExternalDropUrl(GURL("https://example.org/a"),
                                        /*from_renderer=*/true));
  EXPECT_TRUE(IsOpenableExternalDropUrl(GURL("http://example.org/"),
                                        /*from_renderer=*/true));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("file:///Users/me/a.pdf"),
                                         /*from_renderer=*/true));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("javascript:alert(1)"),
                                         /*from_renderer=*/true));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("chrome://settings"),
                                         /*from_renderer=*/true));
}

TEST(ExternalTabDropDataTest, OtherAppsAndFinderMayAlsoOpenFiles) {
  EXPECT_TRUE(IsOpenableExternalDropUrl(GURL("file:///Users/me/a.pdf"),
                                        /*from_renderer=*/false));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("javascript:alert(1)"),
                                         /*from_renderer=*/false));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("data:text/html,x"),
                                         /*from_renderer=*/false));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL("chrome://settings"),
                                         /*from_renderer=*/false));
  EXPECT_FALSE(IsOpenableExternalDropUrl(GURL(), /*from_renderer=*/false));
}

TEST(ExternalTabDropDataTest, LinksKeepOrderTitleAndDropDuplicates) {
  const std::optional<ExternalTabDrop> drop = BuildExternalTabDrop(
      {{GURL("https://a.example/"), u"A"},
       {GURL("javascript:alert(1)"), u"bad"},
       {GURL("https://a.example/"), u"A again"},
       {GURL("https://b.example/"), u""}},
      /*from_renderer=*/false);
  ASSERT_TRUE(drop.has_value());
  ASSERT_EQ(2u, drop->pages.size());
  EXPECT_EQ(GURL("https://a.example/"), drop->pages[0].url);
  EXPECT_EQ(u"A", drop->pages[0].title);
  // A link without a title shows its address instead of an empty row.
  EXPECT_EQ(u"https://b.example/", drop->pages[1].title);
  EXPECT_TRUE(drop->folders.empty());
}

TEST(ExternalTabDropDataTest, NothingOpenableIsNoDrop) {
  EXPECT_FALSE(BuildExternalTabDrop({}, false).has_value());
  EXPECT_FALSE(BuildExternalTabDrop({{GURL("file:///tmp/a.html"), u"a"}},
                                    /*from_renderer=*/true)
                   .has_value());
}

TEST(ExternalTabDropDataTest, OneDropOpensABoundedNumberOfTabs) {
  std::vector<ui::ClipboardUrlInfo> urls;
  for (size_t i = 0; i < kMaxExternalDropTabs + 5; ++i) {
    urls.push_back({GURL("https://example.org/" + base::NumberToString(i)),
                    u"page"});
  }
  const std::optional<ExternalTabDrop> drop =
      BuildExternalTabDrop(urls, /*from_renderer=*/false);
  ASSERT_TRUE(drop.has_value());
  EXPECT_EQ(kMaxExternalDropTabs, drop->pages.size());
}

TEST(ExternalTabDropDataTest, BookmarkFolderBecomesFolderWithPages) {
  const std::optional<ExternalTabDrop> drop =
      BuildExternalTabDropFromBookmarks({FolderElement(
          u"Reise",
          {UrlElement("https://bahn.example/", u"Bahn"),
           FolderElement(u"Hotels",
                         {UrlElement("https://hotel.example/", u"Hotel")}),
           UrlElement("javascript:void(0)", u"Bookmarklet"),
           FolderElement(u"Leer", {})})});
  ASSERT_TRUE(drop.has_value());
  EXPECT_TRUE(drop->pages.empty());
  ASSERT_EQ(1u, drop->folders.size());
  const ExternalDropFolder& folder = drop->folders[0];
  EXPECT_EQ(u"Reise", folder.title);
  EXPECT_EQ(2u, folder.CountPages());
  // The bookmarklet and the empty folder are left out; order is kept.
  ASSERT_EQ(2u, folder.entries.size());
  ASSERT_TRUE(folder.entries[0].page.has_value());
  EXPECT_EQ(u"Bahn", folder.entries[0].page->title);
  ASSERT_TRUE(folder.entries[1].folder.has_value());
  EXPECT_EQ(u"Hotels", folder.entries[1].folder->title);
}

TEST(ExternalTabDropDataTest, SingleBookmarksAreLinks) {
  const std::optional<ExternalTabDrop> drop = BuildExternalTabDropFromBookmarks(
      {UrlElement("https://a.example/", u"A")});
  ASSERT_TRUE(drop.has_value());
  ASSERT_EQ(1u, drop->pages.size());
  EXPECT_TRUE(drop->folders.empty());
}

TEST(ExternalTabDropDataTest, BookmarkImportIsBounded) {
  std::vector<Element> pages;
  for (size_t i = 0; i < kMaxImportedPages + 3; ++i) {
    pages.push_back(
        UrlElement("https://example.org/" + base::NumberToString(i), u"p"));
  }
  const std::optional<ExternalTabDrop> drop = BuildExternalTabDropFromBookmarks(
      {FolderElement(u"Viele", std::move(pages)),
       FolderElement(u"Danach", {UrlElement("https://late.example/", u"x")})});
  ASSERT_TRUE(drop.has_value());
  // The page budget is shared by the whole drop: the second folder gets
  // nothing and, being empty, is not imported.
  ASSERT_EQ(1u, drop->folders.size());
  EXPECT_EQ(kMaxImportedPages, drop->folders[0].CountPages());
}

TEST(ExternalTabDropDataTest, TooDeepBookmarksAreLeftOut) {
  Element deep = UrlElement("https://deep.example/", u"deep");
  for (size_t depth = 0; depth < kMaxImportedFolderDepth + 2; ++depth) {
    deep = FolderElement(u"level", {std::move(deep)});
  }
  EXPECT_FALSE(BuildExternalTabDropFromBookmarks({std::move(deep)}).has_value());
}

TEST(ExternalTabDropDataTest, SidebarTabDragsAreNeverForeignData) {
  ui::OSExchangeData data;
  WriteSavedSidebarTabDragPayload(&data, base::Uuid::GenerateRandomV4(),
                                  u"https://example.org/");
  EXPECT_FALSE(HasExternalTabDropData(data));
  EXPECT_FALSE(ReadExternalTabDrop(data).has_value());
}

TEST(ExternalTabDropDataTest, ReadsALinkFromExchangeData) {
  ui::OSExchangeData data;
  data.SetURL(GURL("https://example.org/page"), u"Beispiel");
  EXPECT_TRUE(HasExternalTabDropData(data));
  const std::optional<ExternalTabDrop> drop = ReadExternalTabDrop(data);
  ASSERT_TRUE(drop.has_value());
  ASSERT_EQ(1u, drop->pages.size());
  EXPECT_EQ(GURL("https://example.org/page"), drop->pages[0].url);
}

TEST(ExternalTabDropDataTest, DropFormatsCoverLinksFilesAndBookmarks) {
  int formats = 0;
  std::set<ui::ClipboardFormatType> types;
  AddExternalTabDropFormats(&formats, &types);
  EXPECT_TRUE(formats & ui::OSExchangeData::URL);
  EXPECT_TRUE(formats & ui::OSExchangeData::FILE_NAME);
  EXPECT_TRUE(types.contains(ui::ClipboardFormatType::BookmarkEntriesType()));
}

}  // namespace
}  // namespace ahoi::drag
