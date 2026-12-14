// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGESTIONS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGESTIONS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "components/search_engines/search_engine_type.h"
#include "url/gurl.h"

class AutocompleteSchemeClassifier;

namespace ahoi {

// The traffic annotation id of the command bar's suggest request. The network
// service's Google request policy (patch 0110) recognises exactly this id.
inline constexpr char kCommandBarWebSuggestAnnotationId[] =
    "ahoi_command_bar_web_suggest";

// Limits of the web group shown above the local results: website rows (the
// guessed site and engine navigations), the search for the typed text, then
// the engine's queries.
inline constexpr size_t kMaximumWebNavigationSuggestions = 2u;
inline constexpr size_t kMaximumWebQuerySuggestions = 3u;
inline constexpr size_t kMaximumWebSuggestions =
    kMaximumWebNavigationSuggestions + 1u + kMaximumWebQuerySuggestions;

// Chromium's SearchProvider scores the verbatim query 1300 when the server
// names no verbatim relevance (SearchProvider::kNonURLVerbatimRelevance).
inline constexpr int kDefaultVerbatimRelevance = 1300;

struct CommandBarWebNavigation {
  GURL url;
  std::u16string description;
  int relevance = 0;

  bool operator==(const CommandBarWebNavigation&) const = default;
};

struct CommandBarWebQuery {
  std::u16string query;
  int relevance = 0;

  bool operator==(const CommandBarWebQuery&) const = default;
};

// One parsed suggest response for exactly `input`.
struct CommandBarWebResults {
  CommandBarWebResults();
  CommandBarWebResults(const CommandBarWebResults&);
  CommandBarWebResults& operator=(const CommandBarWebResults&);
  ~CommandBarWebResults();

  std::u16string input;
  // Both lists are sorted by relevance, highest first.
  std::vector<CommandBarWebNavigation> navigations;
  std::vector<CommandBarWebQuery> queries;
  int verbatim_relevance = kDefaultVerbatimRelevance;
  // The engine scored its top navigation above the verbatim query, the rule
  // Chromium's omnibox uses to let a navigation suggestion become the
  // default. Only server-provided relevances count.
  bool navigation_is_confident = false;

  bool operator==(const CommandBarWebResults&) const = default;
};

// Whether the command bar may send `kind` input to the default engine.
// Typed URLs, scoped local queries and search shortcuts never leave the
// browser; neither does anything in an off-the-record profile or while the
// opt-in pref is off.
bool IsWebSuggestEligible(bool pref_enabled,
                          bool off_the_record,
                          CommandInputKind kind,
                          bool site_search_mode,
                          std::u16string_view input);

// Parses a suggest response with Chromium's SearchSuggestionParser. Returns
// nothing for a malformed response or one answering a different input.
std::optional<CommandBarWebResults> ParseCommandBarWebSuggestions(
    std::string_view json,
    std::u16string_view input,
    const AutocompleteSchemeClassifier& scheme_classifier,
    SearchEngineType engine_type = SEARCH_ENGINE_OTHER);

// Presentation rows for the web group: navigations (at most
// kMaximumWebNavigationSuggestions) first, then queries (at most
// kMaximumWebQuerySuggestions). A query equal to the typed text is dropped:
// the search for the typed text already offers it.
std::vector<CommandBarSuggestion> BuildWebSuggestionRows(
    const CommandBarWebResults& results,
    std::u16string_view engine_name);

// Everything the merge needs to lay out the web group.
struct CommandBarWebGroup {
  CommandBarWebGroup();
  CommandBarWebGroup(CommandBarWebGroup&&);
  CommandBarWebGroup& operator=(CommandBarWebGroup&&);
  ~CommandBarWebGroup();

  // BuildWebSuggestionRows() output; empty while no answer arrived.
  std::vector<CommandBarSuggestion> rows;
  // The engine scored its top navigation above the verbatim query.
  bool navigation_is_confident = false;
  // A locally guessed website whose host resolved (kWebGuessedSite).
  std::optional<CommandBarSuggestion> guessed_site;
  std::u16string engine_name;
  // Trailing label of the search for the typed text ("Mit Google suchen").
  std::u16string search_with_text;
};

// The command bar's final list. Without `web` the local rows come back
// unchanged. With it, the web group comes first: website rows (a confident
// navigation, then the guessed site, then other navigations), the search for
// the typed text moved up from the local rows, then the engine's queries;
// the local rows follow.
//
// Exactly one row is the Enter default and it is never an engine query or
// the guessed site: the top navigation when the engine marked it confident
// and the input is not a typed URL; otherwise today's default, the first
// local row (a typed URL, a local result or the website-search offer), and
// without one the search for the typed text. A website row whose destination
// is already a local row is dropped in favour of the local row, and the
// guessed site is dropped when a navigation or a local row has its host.
std::vector<CommandBarSuggestion> MergeWebAndLocalSuggestions(
    std::optional<CommandBarWebGroup> web,
    std::vector<CommandBarSuggestion> local_rows,
    bool input_is_url);

bool IsWebSuggestion(const CommandBarSuggestion& suggestion);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGESTIONS_H_
