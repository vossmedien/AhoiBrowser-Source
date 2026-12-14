// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_folder_name_suggestion.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {
namespace {

FolderNamePage Page(std::u16string title, std::string host = std::string()) {
  return {.title = std::move(title), .host = std::move(host)};
}

TEST(SidebarFolderNameSuggestionTest, ASharedTitlePartIsTheName) {
  EXPECT_EQ(
      SuggestFolderName({Page(u"Dune (2021) – IMDb", "www.imdb.com"),
                         Page(u"Arrival (2016) – IMDb", "www.imdb.com"),
                         Page(u"Blade Runner 2049 – IMDb", "m.imdb.com")}),
      u"IMDb");
  EXPECT_EQ(SuggestFolderName({Page(u"Rechnung 12 - Google Docs"),
                               Page(u"Angebot | Google Docs")}),
            u"Google Docs");
}

TEST(SidebarFolderNameSuggestionTest, TheMoreSpecificSharedPartComesFirst) {
  EXPECT_EQ(
      SuggestFolderName({Page(u"Issues · vossmedien/ahoi · GitHub"),
                         Page(u"Pull requests · vossmedien/ahoi · GitHub")}),
      u"vossmedien/ahoi");
  EXPECT_EQ(
      SuggestFolderName({Page(u"Array.prototype.map() - JavaScript | MDN"),
                         Page(u"Promise - JavaScript | MDN"),
                         Page(u"Grid - CSS | MDN")}),
      u"MDN");
}

TEST(SidebarFolderNameSuggestionTest, MostPagesAreEnough) {
  EXPECT_EQ(SuggestFolderName({Page(u"Startseite - Tagesschau"),
                               Page(u"Wetter - Tagesschau"),
                               Page(u"Sport - Tagesschau"),
                               Page(u"Rezept Apfelkuchen")}),
            u"Tagesschau");
  // Half is not most.
  EXPECT_EQ(
      SuggestFolderName({Page(u"Wetter - Tagesschau", "tagesschau.example"),
                         Page(u"Sport - Tagesschau", "tagesschau.example"),
                         Page(u"Rezept Apfelkuchen", "kochen.example"),
                         Page(u"Fahrplan Hamburg", "bahn.example")}),
      u"");
}

TEST(SidebarFolderNameSuggestionTest, CapitalsAndAnUnreadCountDoNotMatter) {
  EXPECT_EQ(SuggestFolderName(
                {Page(u"(3) Posteingang - Mail"), Page(u"Entwürfe - MAIL")}),
            u"Mail");
  EXPECT_EQ(SuggestFolderName(
                {Page(u"Preise – ÜBERSICHT"), Page(u"Termine – Übersicht")}),
            u"ÜBERSICHT");
  EXPECT_EQ(SuggestFolderName({Page(u"(2) Chat"), Page(u"(14) Chat")}),
            u"Chat");
}

TEST(SidebarFolderNameSuggestionTest, AMarkOnlySeparatesBetweenSpaces) {
  EXPECT_EQ(SuggestFolderName({Page(u"Re: Plan"), Page(u"Aw: Plan")}),
            u"Plan");
  EXPECT_EQ(SuggestFolderName({Page(u"T-Shirt rot"), Page(u"T-Shirt blau")}),
            u"Shirt");
  EXPECT_EQ(SuggestFolderName({Page(u"Bericht :: Intern"), Page(u"Intern")}),
            u"Intern");
}

TEST(SidebarFolderNameSuggestionTest, TheSharedHostNamesPagesWithoutAPart) {
  EXPECT_EQ(SuggestFolderName({Page(u"Urlaubsantrag", "www.intranet.example"),
                               Page(u"Speiseplan", "www.intranet.example")}),
            u"intranet.example");
  EXPECT_EQ(SuggestFolderName({Page(u"", "docs.example.com"),
                               Page(u"", "docs.example.com")}),
            u"docs.example.com");
  EXPECT_EQ(SuggestFolderName({Page(u"Urlaubsantrag", "a.example"),
                               Page(u"Speiseplan", "b.example")}),
            u"");
}

TEST(SidebarFolderNameSuggestionTest, ASharedWordNamesPagesOfSeveralSites) {
  EXPECT_EQ(
      SuggestFolderName({Page(u"Hotels in Lissabon", "hotel.example"),
                         Page(u"Lissabon: Sehenswürdigkeiten", "reise.example"),
                         Page(u"Flüge nach Lissabon", "flug.example")}),
      u"Lissabon");
  // Among equally frequent words the longer one says more.
  EXPECT_EQ(SuggestFolderName({Page(u"Hotel Lissabon", "a.example"),
                               Page(u"Hotel Lissabon Preise", "b.example")}),
            u"Lissabon");
}

TEST(SidebarFolderNameSuggestionTest, FillerWordsAndNumbersAreNoName) {
  EXPECT_EQ(SuggestFolderName({Page(u"Die besten Rezepte", "a.example"),
                               Page(u"Die neue Musik", "b.example")}),
            u"");
  EXPECT_EQ(SuggestFolderName({Page(u"Bericht 2026", "a.example"),
                               Page(u"Planung 2026", "b.example")}),
            u"");
  EXPECT_EQ(SuggestFolderName({Page(u"Wetter Hamburg", "a.example"),
                               Page(u"Rezept Apfelkuchen", "b.example")}),
            u"");
}

TEST(SidebarFolderNameSuggestionTest, OnePageOrNoneHasNoSuggestion) {
  EXPECT_EQ(SuggestFolderName({}), u"");
  EXPECT_EQ(SuggestFolderName({Page(u"Dune (2021) – IMDb", "www.imdb.com")}),
            u"");
}

TEST(SidebarFolderNameSuggestionTest, AnOverlongPartIsNotAName) {
  const std::u16string long_part(41, u'a');
  EXPECT_EQ(SuggestFolderName({Page(u"Eins - " + long_part, "a.example"),
                               Page(u"Zwei - " + long_part, "b.example")}),
            u"");
}

}  // namespace
}  // namespace ahoi::sidebar
