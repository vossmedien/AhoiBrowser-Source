// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

#include "base/i18n/case_conversion.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_scheme_classifier.h"
#include "components/omnibox/browser/search_suggestion_parser.h"
#include "url/url_constants.h"

namespace ahoi {

namespace {

// Longer input is rarely a query and may be pasted private text.
constexpr size_t kMaximumSuggestInputLength = 256u;

bool IsSafeDestination(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.has_username() &&
         !url.has_password() && !url.host().empty();
}

std::u16string Fold(std::u16string_view text) {
  return base::i18n::FoldCase(
      base::CollapseWhitespace(std::u16string(text), true));
}

}  // namespace

CommandBarWebResults::CommandBarWebResults() = default;
CommandBarWebResults::CommandBarWebResults(const CommandBarWebResults&) =
    default;
CommandBarWebResults& CommandBarWebResults::operator=(
    const CommandBarWebResults&) = default;
CommandBarWebResults::~CommandBarWebResults() = default;

bool IsWebSuggestEligible(bool pref_enabled,
                          bool off_the_record,
                          CommandInputKind kind,
                          bool site_search_mode,
                          std::u16string_view input) {
  const std::u16string_view trimmed =
      base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL);
  return pref_enabled && !off_the_record && !site_search_mode &&
         kind == CommandInputKind::kLocalOrSearch && !trimmed.empty() &&
         trimmed.size() <= kMaximumSuggestInputLength;
}

std::optional<CommandBarWebResults> ParseCommandBarWebSuggestions(
    std::string_view json,
    std::u16string_view input,
    const AutocompleteSchemeClassifier& scheme_classifier,
    SearchEngineType engine_type) {
  const std::optional<base::ListValue> root =
      SearchSuggestionParser::DeserializeJsonData(json);
  if (!root) {
    return std::nullopt;
  }
  const AutocompleteInput autocomplete_input(
      std::u16string(input), metrics::OmniboxEventProto::OTHER,
      scheme_classifier);
  SearchSuggestionParser::Results parsed;
  SearchSuggestionParser::ParseSuggestResultsOptions options;
  options.search_engine_type = engine_type;
  if (!SearchSuggestionParser::ParseSuggestResults(
          *root, autocomplete_input, scheme_classifier,
          /*default_result_relevance=*/0, /*is_keyword_result=*/false,
          options, &parsed)) {
    return std::nullopt;
  }

  CommandBarWebResults results;
  results.input = std::u16string(input);
  if (parsed.verbatim_relevance >= 0) {
    results.verbatim_relevance = parsed.verbatim_relevance;
  }
  for (const auto& navigation : parsed.navigation_results) {
    if (!IsSafeDestination(navigation.url())) {
      continue;
    }
    results.navigations.push_back({
        .url = navigation.url(),
        .description = navigation.description(),
        .relevance = navigation.relevance(),
    });
  }
  for (const auto& query : parsed.suggest_results) {
    // Plain and entity queries only: tail, calculator and other rich types
    // need presentation the command bar does not have.
    if ((query.type() != omnibox::AutocompleteMatchType::kSearchSuggest &&
         query.type() !=
             omnibox::AutocompleteMatchType::kSearchSuggestEntity) ||
        query.suggestion().empty()) {
      continue;
    }
    results.queries.push_back(
        {.query = query.suggestion(), .relevance = query.relevance()});
  }
  // Ties keep the server's order.
  const auto by_relevance = [](const auto& left, const auto& right) {
    return left.relevance > right.relevance;
  };
  std::ranges::stable_sort(results.queries, by_relevance);
  std::ranges::stable_sort(results.navigations, by_relevance);
  // Without server relevances every score is the parser's placeholder, so no
  // navigation is confident.
  results.navigation_is_confident =
      parsed.relevances_from_server && !results.navigations.empty() &&
      results.navigations.front().relevance > results.verbatim_relevance;
  return results;
}

std::vector<CommandBarSuggestion> BuildWebSuggestionRows(
    const CommandBarWebResults& results,
    std::u16string_view engine_name) {
  std::vector<CommandBarSuggestion> rows;
  std::set<GURL> seen_destinations;
  for (const auto& navigation : results.navigations) {
    if (rows.size() == kMaximumWebNavigationSuggestions) {
      break;
    }
    if (!IsSafeDestination(navigation.url) ||
        !seen_destinations.insert(navigation.url).second) {
      continue;
    }
    const std::u16string host = base::UTF8ToUTF16(navigation.url.host());
    rows.push_back({
        .kind = CommandBarSuggestionKind::kWebNavigation,
        .title = navigation.description.empty() ? host
                                                : navigation.description,
        .subtitle = host,
        .destination_url = navigation.url,
    });
  }
  const std::u16string typed = Fold(results.input);
  std::set<std::u16string> seen_queries = {typed};
  size_t query_count = 0u;
  for (const auto& query : results.queries) {
    if (query_count == kMaximumWebQuerySuggestions) {
      break;
    }
    if (!seen_queries.insert(Fold(query.query)).second) {
      continue;
    }
    rows.push_back({
        .kind = CommandBarSuggestionKind::kWebQuery,
        .title = query.query,
        // The group header names the engine (design A); the row stays quiet.
        .engine_name = std::u16string(engine_name),
    });
    ++query_count;
  }
  return rows;
}

bool IsWebSuggestion(const CommandBarSuggestion& suggestion) {
  return suggestion.kind == CommandBarSuggestionKind::kWebNavigation ||
         suggestion.kind == CommandBarSuggestionKind::kWebQuery ||
         suggestion.kind == CommandBarSuggestionKind::kWebGuessedSite;
}

CommandBarWebGroup::CommandBarWebGroup() = default;
CommandBarWebGroup::CommandBarWebGroup(CommandBarWebGroup&&) = default;
CommandBarWebGroup& CommandBarWebGroup::operator=(CommandBarWebGroup&&) =
    default;
CommandBarWebGroup::~CommandBarWebGroup() = default;

namespace {

// "www.example.de" and "example.de" name the same website here.
std::string_view SiteHost(const GURL& url) {
  std::string_view host = url.host();
  if (host.starts_with("www.")) {
    host.remove_prefix(4u);
  }
  return host;
}

bool HasSiteHost(const CommandBarSuggestion& row, std::string_view host) {
  return row.destination_url.has_value() &&
         row.destination_url->is_valid() &&
         SiteHost(*row.destination_url) == host;
}

}  // namespace

std::vector<CommandBarSuggestion> MergeWebAndLocalSuggestions(
    std::optional<CommandBarWebGroup> web,
    std::vector<CommandBarSuggestion> local_rows,
    bool input_is_url) {
  if (!web.has_value()) {
    return local_rows;
  }
  for (auto& row : local_rows) {
    row.is_default = false;
    row.group = CommandBarSuggestionGroup::kLocal;
  }
  std::vector<CommandBarSuggestion> navigations;
  std::vector<CommandBarSuggestion> queries;
  for (auto& row : web->rows) {
    row.is_default = false;
    if (row.kind == CommandBarSuggestionKind::kWebNavigation) {
      navigations.push_back(std::move(row));
    } else if (row.kind == CommandBarSuggestionKind::kWebQuery &&
               queries.size() < kMaximumWebQuerySuggestions) {
      queries.push_back(std::move(row));
    }
  }

  bool confident_top = web->navigation_is_confident && !input_is_url &&
                       !navigations.empty();
  std::optional<size_t> local_default;
  // The local row is richer: it can activate an open tab or a saved page.
  for (size_t index = 0; index < navigations.size();) {
    const CommandBarSuggestion& row = navigations[index];
    const auto local = std::ranges::find_if(
        local_rows, [&row](const CommandBarSuggestion& candidate) {
          return row.destination_url.has_value() &&
                 candidate.destination_url == row.destination_url;
        });
    if (local == local_rows.end()) {
      ++index;
      continue;
    }
    if (index == 0u && confident_top) {
      local_default = static_cast<size_t>(local - local_rows.begin());
      confident_top = false;
    }
    navigations.erase(navigations.begin() +
                      static_cast<std::ptrdiff_t>(index));
  }

  std::optional<CommandBarSuggestion> guessed = std::move(web->guessed_site);
  if (guessed.has_value()) {
    const std::string host(guessed->destination_url.has_value()
                               ? SiteHost(*guessed->destination_url)
                               : std::string_view());
    const auto same_site = [&host](const CommandBarSuggestion& row) {
      return HasSiteHost(row, host);
    };
    if (host.empty() || std::ranges::any_of(navigations, same_site) ||
        std::ranges::any_of(local_rows, same_site)) {
      guessed.reset();
    } else {
      guessed->is_default = false;
    }
  }

  std::vector<CommandBarSuggestion> websites;
  auto next_navigation = navigations.begin();
  if (confident_top) {
    websites.push_back(std::move(*next_navigation++));
  }
  if (guessed.has_value()) {
    websites.push_back(std::move(*guessed));
  }
  for (; next_navigation != navigations.end() &&
         websites.size() < kMaximumWebNavigationSuggestions;
       ++next_navigation) {
    websites.push_back(std::move(*next_navigation));
  }

  // The search for exactly the typed text leads the engine's queries.
  std::optional<CommandBarSuggestion> verbatim;
  const auto search = std::ranges::find_if(
      local_rows, [](const CommandBarSuggestion& row) {
        return row.kind == CommandBarSuggestionKind::kInputFallback &&
               !row.destination_url.has_value();
      });
  if (search != local_rows.end()) {
    if (local_default.has_value() &&
        *local_default > static_cast<size_t>(search - local_rows.begin())) {
      --*local_default;
    }
    verbatim = std::move(*search);
    local_rows.erase(search);
    if (!web->search_with_text.empty()) {
      verbatim->secondary_text = web->search_with_text;
    }
  }

  std::vector<CommandBarSuggestion> rows = std::move(websites);
  const size_t verbatim_index = rows.size();
  if (verbatim.has_value()) {
    rows.push_back(std::move(*verbatim));
  }
  std::ranges::move(queries, std::back_inserter(rows));
  for (auto& row : rows) {
    row.group = CommandBarSuggestionGroup::kWeb;
    row.engine_name = web->engine_name;
  }

  if (confident_top) {
    rows.front().is_default = true;
  } else if (local_default.has_value()) {
    local_rows[*local_default].is_default = true;
  } else if (!local_rows.empty()) {
    local_rows.front().is_default = true;
  } else if (verbatim_index < rows.size() &&
             rows[verbatim_index].kind ==
                 CommandBarSuggestionKind::kInputFallback) {
    rows[verbatim_index].is_default = true;
  }
  std::ranges::move(local_rows, std::back_inserter(rows));
  return rows;
}

}  // namespace ahoi
