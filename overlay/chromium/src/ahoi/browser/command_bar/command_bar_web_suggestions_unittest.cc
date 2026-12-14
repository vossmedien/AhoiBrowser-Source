// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_domain_guess.h"
#include "components/omnibox/browser/test_scheme_classifier.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

// Shape of a real www.google.com/complete/search?client=chrome answer
// (7 November 2026), shortened.
constexpr char kGithubResponse[] =
    R"()]}')"
    "\n"
    R"(["github",["github copilot","https://github.com/","github login",)"
    R"("GitHub","github desktop"],["","How people build software","","",""],)"
    R"([],{"google:suggestrelevance":[850,849,601,600,560],)"
    R"("google:suggesttype":["QUERY","NAVIGATION","QUERY","QUERY","QUERY"],)"
    R"("google:verbatimrelevance":1300}])";

constexpr char kConfidentResponse[] =
    R"(["schnäppchen fuchs",["https://www.schnaeppchenfuchs.com/",)"
    R"("schnäppchenfuchs","https://de.wikipedia.org/wiki/Fuchs"],)"
    R"(["Schnäppchenfuchs – Deals","",""],[],)"
    R"({"google:suggestrelevance":[1400,601,700],)"
    R"("google:suggesttype":["NAVIGATION","QUERY","NAVIGATION"],)"
    R"("google:verbatimrelevance":851}])";

std::optional<CommandBarWebResults> Parse(std::string_view json,
                                          std::u16string_view input) {
  TestSchemeClassifier classifier;
  return ParseCommandBarWebSuggestions(json, input, classifier);
}

CommandBarSuggestion Local(std::u16string title, std::optional<GURL> url) {
  return {.kind = CommandBarSuggestionKind::kLocalItem,
          .title = std::move(title),
          .destination_url = std::move(url)};
}

CommandBarSuggestion SearchFallback(std::u16string text) {
  return {.kind = CommandBarSuggestionKind::kInputFallback,
          .title = std::move(text),
          .secondary_text = u"Google"};
}

std::vector<std::u16string> Titles(
    const std::vector<CommandBarSuggestion>& rows) {
  std::vector<std::u16string> titles;
  for (const auto& row : rows) {
    titles.push_back(row.title);
  }
  return titles;
}

size_t DefaultIndex(const std::vector<CommandBarSuggestion>& rows) {
  size_t count = 0;
  size_t index = rows.size();
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].is_default) {
      ++count;
      index = i;
    }
  }
  EXPECT_EQ(count, 1u);
  return index;
}

}  // namespace

TEST(CommandBarWebSuggestionsTest, ParsesNavigationAndQueries) {
  const auto results = Parse(kGithubResponse, u"github");
  ASSERT_TRUE(results);
  EXPECT_EQ(results->input, u"github");
  ASSERT_EQ(results->navigations.size(), 1u);
  EXPECT_EQ(results->navigations[0].url, GURL("https://github.com/"));
  EXPECT_EQ(results->navigations[0].description, u"How people build software");
  EXPECT_EQ(results->navigations[0].relevance, 849);
  ASSERT_EQ(results->queries.size(), 4u);
  EXPECT_EQ(results->queries[0].query, u"github copilot");
  EXPECT_EQ(results->queries[0].relevance, 850);
  EXPECT_EQ(results->verbatim_relevance, 1300);
  // 849 is below the verbatim 1300: Enter keeps searching, as in Chromium.
  EXPECT_FALSE(results->navigation_is_confident);
}

TEST(CommandBarWebSuggestionsTest, ConfidentNavigationOutranksVerbatim) {
  const auto results = Parse(kConfidentResponse, u"schnäppchen fuchs");
  ASSERT_TRUE(results);
  ASSERT_EQ(results->navigations.size(), 2u);
  EXPECT_EQ(results->navigations[0].url,
            GURL("https://www.schnaeppchenfuchs.com/"));
  EXPECT_EQ(results->navigations[1].relevance, 700);
  EXPECT_EQ(results->verbatim_relevance, 851);
  EXPECT_TRUE(results->navigation_is_confident);
}

TEST(CommandBarWebSuggestionsTest, NoServerRelevanceIsNeverConfident) {
  const auto results = Parse(
      R"(["fuchs",["https://fuchs.example/"],[""],[],)"
      R"({"google:suggesttype":["NAVIGATION"]}])",
      u"fuchs");
  ASSERT_TRUE(results);
  ASSERT_EQ(results->navigations.size(), 1u);
  EXPECT_EQ(results->verbatim_relevance, kDefaultVerbatimRelevance);
  EXPECT_FALSE(results->navigation_is_confident);
}

TEST(CommandBarWebSuggestionsTest, RejectsMalformedOrForeignResponses) {
  EXPECT_FALSE(Parse("", u"github"));
  EXPECT_FALSE(Parse("{\"not\":\"a list\"}", u"github"));
  EXPECT_FALSE(Parse("[\"github\"", u"github"));
  // An answer to an older keystroke never shows for the current input.
  EXPECT_FALSE(Parse(kGithubResponse, u"githu"));
}

TEST(CommandBarWebSuggestionsTest, DropsNavigationWithoutWebDestination) {
  const auto results = Parse(
      R"json(["x",["javascript:alert(1)","ftp://files.example/"],["",""],[],)json"
      R"json({"google:suggestrelevance":[1500,1500],)json"
      R"json("google:suggesttype":["NAVIGATION","NAVIGATION"]}])json",
      u"x");
  ASSERT_TRUE(results);
  EXPECT_TRUE(results->navigations.empty());
  EXPECT_FALSE(results->navigation_is_confident);
}

TEST(CommandBarWebSuggestionsTest, RowsPutNavigationsFirstWithinLimits) {
  CommandBarWebResults results;
  results.input = u"Fuchs";
  results.navigations = {
      {GURL("https://a.example/"), u"A", 900},
      {GURL("https://b.example/"), u"", 800},
      {GURL("https://c.example/"), u"C", 700},
  };
  results.queries = {{u"fuchs", 600},  // the typed text, case-folded
                     {u"fuchs bau", 590},
                     {u"fuchs tier", 580},
                     {u"fuchs film", 570}};
  const auto rows = BuildWebSuggestionRows(results, u"Google");
  // Two navigations, then three queries; the typed text itself is dropped.
  ASSERT_EQ(rows.size(), kMaximumWebNavigationSuggestions +
                             kMaximumWebQuerySuggestions);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kWebNavigation);
  EXPECT_EQ(rows[0].title, u"A");
  EXPECT_EQ(rows[0].subtitle, u"a.example");
  EXPECT_EQ(rows[1].title, u"b.example");  // no description: the host
  EXPECT_EQ(rows[1].destination_url, GURL("https://b.example/"));
  EXPECT_EQ(rows[2].kind, CommandBarSuggestionKind::kWebQuery);
  EXPECT_EQ(rows[2].title, u"fuchs bau");
  EXPECT_EQ(rows[2].engine_name, u"Google");
  EXPECT_TRUE(rows[2].secondary_text.empty());
  EXPECT_EQ(rows[3].title, u"fuchs tier");
  EXPECT_EQ(rows[4].title, u"fuchs film");
}

namespace {

CommandBarSuggestion Navigation(std::u16string title, GURL url) {
  return {.kind = CommandBarSuggestionKind::kWebNavigation,
          .title = std::move(title),
          .destination_url = std::move(url)};
}

CommandBarSuggestion Query(std::u16string text) {
  return {.kind = CommandBarSuggestionKind::kWebQuery, .title = std::move(text)};
}

CommandBarSuggestion Guess(std::string_view host) {
  return BuildGuessedSiteRow(host, u"Website", u"Vorschau");
}

CommandBarWebGroup Group(std::vector<CommandBarSuggestion> rows,
                         bool confident = false,
                         std::optional<CommandBarSuggestion> guess = {}) {
  CommandBarWebGroup group;
  group.rows = std::move(rows);
  group.navigation_is_confident = confident;
  group.guessed_site = std::move(guess);
  group.engine_name = u"Google";
  group.search_with_text = u"Mit Google suchen";
  return group;
}

}  // namespace

// The screenshot of 7 November 2026: only engine queries came back. The
// search for the typed text leads them and stays the Enter default.
TEST(CommandBarWebSuggestionsTest, QuerySuggestionsNeverBecomeTheDefault) {
  const auto rows = MergeWebAndLocalSuggestions(
      Group({Query(u"schnäppchenfuchs de"), Query(u"schnäppchenfuchs leasing"),
             Query(u"schnäppchenfuchs auto"), Query(u"schnäppchenfuchs x")}),
      {SearchFallback(u"schnäppchenfuchs")}, /*input_is_url=*/false);
  EXPECT_EQ(Titles(rows),
            (std::vector<std::u16string>{
                u"schnäppchenfuchs", u"schnäppchenfuchs de",
                u"schnäppchenfuchs leasing", u"schnäppchenfuchs auto"}));
  EXPECT_EQ(DefaultIndex(rows), 0u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kInputFallback);
  EXPECT_EQ(rows[0].secondary_text, u"Mit Google suchen");
  for (const auto& row : rows) {
    EXPECT_EQ(row.group, CommandBarSuggestionGroup::kWeb);
    EXPECT_EQ(row.engine_name, u"Google");
  }
}

TEST(CommandBarWebSuggestionsTest, WebGroupOrderAndConfidentDefault) {
  const std::vector<CommandBarSuggestion> local = {
      Local(u"Fuchs History", GURL("https://history.example/")),
      SearchFallback(u"schnäppchen fuchs")};
  const auto web = [] {
    return Group({Navigation(u"Schnäppchenfuchs",
                             GURL("https://www.schnaeppchenfuchs.com/")),
                  Query(u"fuchs deals")},
                 /*confident=*/true, Guess("schnaeppchenfuchs.de"));
  };

  // Confident: the engine's site comes first and is the default; then the
  // guessed site, the search for the typed text and the queries.
  const auto confident = MergeWebAndLocalSuggestions(web(), local, false);
  EXPECT_EQ(Titles(confident),
            (std::vector<std::u16string>{
                u"Schnäppchenfuchs", u"schnaeppchenfuchs.de",
                u"schnäppchen fuchs", u"fuchs deals", u"Fuchs History"}));
  EXPECT_EQ(DefaultIndex(confident), 0u);
  EXPECT_EQ(confident.back().group, CommandBarSuggestionGroup::kLocal);

  // Not confident: the guessed site leads, the default is today's, the
  // first local row.
  CommandBarWebGroup plain = web();
  plain.navigation_is_confident = false;
  const auto rows = MergeWebAndLocalSuggestions(std::move(plain), local, false);
  EXPECT_EQ(Titles(rows),
            (std::vector<std::u16string>{
                u"schnaeppchenfuchs.de", u"Schnäppchenfuchs",
                u"schnäppchen fuchs", u"fuchs deals", u"Fuchs History"}));
  EXPECT_EQ(rows[DefaultIndex(rows)].title, u"Fuchs History");
  EXPECT_FALSE(rows[0].is_default);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kWebGuessedSite);
}

TEST(CommandBarWebSuggestionsTest, GuessedSiteIsNeverTheDefault) {
  const auto rows = MergeWebAndLocalSuggestions(
      Group({}, false, Guess("schnaeppchenfuchs.de")),
      {SearchFallback(u"schnäppchen fuchs")}, false);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kWebGuessedSite);
  EXPECT_EQ(rows[0].destination_url, GURL("https://schnaeppchenfuchs.de/"));
  EXPECT_EQ(DefaultIndex(rows), 1u);
}

TEST(CommandBarWebSuggestionsTest, TypedUrlStaysDefault) {
  CommandBarSuggestion typed{.kind = CommandBarSuggestionKind::kInputFallback,
                             .title = u"spiegel.de",
                             .destination_url = GURL("https://spiegel.de/")};
  const auto rows = MergeWebAndLocalSuggestions(
      Group({Navigation(u"Other", GURL("https://other.example/"))},
            /*confident=*/true),
      {typed}, /*input_is_url=*/true);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[DefaultIndex(rows)].title, u"spiegel.de");
}

TEST(CommandBarWebSuggestionsTest, LocalExactMatchStaysTheDefault) {
  // A local result still wins Enter over the search for the typed text,
  // exactly as without web suggestions.
  const std::vector<CommandBarSuggestion> local = {
      Local(u"GitHub (open tab)", GURL("https://github.com/")),
      SearchFallback(u"github")};
  const auto rows = MergeWebAndLocalSuggestions(Group({Query(u"github login")}),
                                                local, false);
  EXPECT_EQ(Titles(rows),
            (std::vector<std::u16string>{u"github", u"github login",
                                         u"GitHub (open tab)"}));
  EXPECT_EQ(DefaultIndex(rows), 2u);
  // And without the web group nothing changes at all.
  EXPECT_EQ(MergeWebAndLocalSuggestions(std::nullopt, local, false), local);
}

TEST(CommandBarWebSuggestionsTest, LocalRowWinsForTheSameDestination) {
  const GURL github("https://github.com/");
  const std::vector<CommandBarSuggestion> local = {
      Local(u"Notes", GURL("https://notes.example/")),
      Local(u"GitHub (open tab)", github), SearchFallback(u"github")};
  const auto rows = MergeWebAndLocalSuggestions(
      Group({Navigation(u"GitHub (web)", github), Query(u"github login")},
            /*confident=*/true),
      local, false);
  EXPECT_EQ(Titles(rows),
            (std::vector<std::u16string>{u"github", u"github login", u"Notes",
                                         u"GitHub (open tab)"}));
  // The confident destination is still the default, through the local row.
  EXPECT_EQ(DefaultIndex(rows), 3u);
}

TEST(CommandBarWebSuggestionsTest, GuessedSiteDeduplicatesByHost) {
  // The engine named the same site: one row, the engine's.
  auto rows = MergeWebAndLocalSuggestions(
      Group({Navigation(u"Schnäppchenfuchs",
                        GURL("https://www.schnaeppchenfuchs.de/deals"))},
            false, Guess("schnaeppchenfuchs.de")),
      {SearchFallback(u"schnäppchenfuchs")}, false);
  EXPECT_EQ(Titles(rows), (std::vector<std::u16string>{u"Schnäppchenfuchs",
                                                       u"schnäppchenfuchs"}));
  // A local row for that site: the local row stays, the guess goes.
  rows = MergeWebAndLocalSuggestions(
      Group({}, false, Guess("schnaeppchenfuchs.de")),
      {Local(u"Schnäppchenfuchs", GURL("https://schnaeppchenfuchs.de/")),
       SearchFallback(u"schnäppchenfuchs")},
      false);
  EXPECT_EQ(Titles(rows), (std::vector<std::u16string>{u"schnäppchenfuchs",
                                                       u"Schnäppchenfuchs"}));
  EXPECT_EQ(rows[DefaultIndex(rows)].kind, CommandBarSuggestionKind::kLocalItem);
}

TEST(CommandBarWebSuggestionsTest, WebsiteRowsAndQueriesAreCapped) {
  const auto rows = MergeWebAndLocalSuggestions(
      Group({Navigation(u"A", GURL("https://a.example/")),
             Navigation(u"B", GURL("https://b.example/")), Query(u"q1"),
             Query(u"q2"), Query(u"q3"), Query(u"q4")},
            false, Guess("fuchs.de")),
      {SearchFallback(u"fuchs")}, false);
  EXPECT_EQ(Titles(rows),
            (std::vector<std::u16string>{u"fuchs.de", u"A", u"fuchs", u"q1",
                                         u"q2", u"q3"}));
  EXPECT_LE(rows.size(), kMaximumWebSuggestions);
  EXPECT_EQ(DefaultIndex(rows), 2u);
}

TEST(CommandBarWebSuggestionsTest, WithoutAnySearchNoWebRowIsDefault) {
  const auto rows =
      MergeWebAndLocalSuggestions(Group({Query(u"a")}), {}, false);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_FALSE(rows[0].is_default);
  EXPECT_TRUE(MergeWebAndLocalSuggestions(Group({}), {}, false).empty());
}

TEST(CommandBarWebSuggestionsTest, EligibilityIsOptInAndSearchInputOnly) {
  const auto eligible = [](bool pref, bool otr, CommandInputKind kind,
                           bool site_search, std::u16string_view text) {
    return IsWebSuggestEligible(pref, otr, kind, site_search, text);
  };
  EXPECT_TRUE(eligible(true, false, CommandInputKind::kLocalOrSearch, false,
                       u"schnäppchen fuchs"));
  // Off by default (privacy_defaults.cc) and never in a private profile.
  EXPECT_FALSE(eligible(false, false, CommandInputKind::kLocalOrSearch, false,
                        u"fuchs"));
  EXPECT_FALSE(eligible(true, true, CommandInputKind::kLocalOrSearch, false,
                        u"fuchs"));
  // Typed URLs, local scopes, search shortcuts and site search stay local.
  EXPECT_FALSE(
      eligible(true, false, CommandInputKind::kUrl, false, u"spiegel.de"));
  EXPECT_FALSE(
      eligible(true, false, CommandInputKind::kLocalOnly, false, u"@tabs x"));
  EXPECT_FALSE(eligible(true, false, CommandInputKind::kSearchShortcut, false,
                        u"g fuchs"));
  EXPECT_FALSE(eligible(true, false, CommandInputKind::kLocalOrSearch, true,
                        u"fuchs"));
  EXPECT_FALSE(
      eligible(true, false, CommandInputKind::kLocalOrSearch, false, u"   "));
  EXPECT_FALSE(eligible(true, false, CommandInputKind::kLocalOrSearch, false,
                        std::u16string(257, u'a')));
}

}  // namespace ahoi
