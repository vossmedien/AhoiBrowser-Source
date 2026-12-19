// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Bookmark rows, `!bangs`, the direct answers and "Suche zuerst" on top of
// the command bar's ranked local rows (ARDIA comparison Z4, issue #80).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_bangs.h"
#include "ahoi/browser/command_bar/command_bar_bookmark_rows.h"
#include "ahoi/browser/command_bar/command_bar_controller.h"
#include "ahoi/browser/command_bar/command_bar_inline_completion.h"
#include "ahoi/browser/command_bar/command_bar_prefs.h"
#include "ahoi/browser/command_bar/command_bar_quick_answers.h"
#include "ahoi/browser/command_bar/command_bar_search_rows.h"
#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/command_bar/command_execution_adapter.h"
#include "ahoi/browser/navigation/command_service.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/string_util.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/titled_url_match.h"
#include "components/bookmarks/browser/titled_url_node.h"
#include "components/prefs/pref_service.h"
#include "components/query_parser/query_parser.h"

namespace ahoi {

namespace {

// Bookmarks among the five local rows; history and tabs keep the rest.
constexpr size_t kMaximumBookmarkRows = 3u;
constexpr size_t kMaximumLocalRows = 5u;

bool UsesGermanLabels() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

}  // namespace

std::vector<CommandBarSuggestion> CommandBarController::AddBookmarkRows(
    std::u16string_view input,
    std::vector<CommandBarSuggestion> local_suggestions) {
  Profile* profile = browser_->GetProfile();
  // The profile's own bookmarks, never in an off-the-record or guest window.
  if (!profile || !profile->IsRegularProfile() || profile->IsOffTheRecord() ||
      !execution_adapter_) {
    return local_suggestions;
  }
  const CommandInputKind kind = execution_adapter_->GetInputKind(input);
  if (kind != CommandInputKind::kLocalOrSearch &&
      kind != CommandInputKind::kUrl) {
    return local_suggestions;
  }
  const bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(profile);
  const std::u16string query(base::TrimWhitespace(input, base::TRIM_ALL));
  if (!model || !model->loaded() || query.empty()) {
    return local_suggestions;
  }
  std::vector<CommandBarBookmarkMatch> matches;
  for (const bookmarks::TitledUrlMatch& match : model->GetBookmarksMatching(
           query, kMaximumBookmarkRows,
           query_parser::MatchingAlgorithm::DEFAULT)) {
    if (match.node) {
      matches.push_back({.title = match.node->GetTitledUrlNodeTitle(),
                         .url = match.node->GetTitledUrlNodeUrl()});
    }
  }
  std::vector<CommandBarSuggestion> bookmark_rows =
      BuildBookmarkRows(matches, UsesGermanLabels(), kMaximumBookmarkRows);
  for (CommandBarSuggestion& row : bookmark_rows) {
    // The local favicon database only: typing never contacts a bookmarked
    // site; without a stored icon the row shows the globe.
    row.icon = GetOrRequestFavicon(*row.destination_url);
  }
  return MergeBookmarkRows(std::move(local_suggestions),
                           std::move(bookmark_rows), kMaximumLocalRows);
}

std::vector<CommandBarSuggestion> CommandBarController::FinishSuggestions(
    std::u16string_view input,
    std::vector<CommandBarSuggestion> suggestions) {
  const PrefService& prefs = *browser_->GetProfile()->GetPrefs();
  const bool german_labels = UsesGermanLabels();
  const bool bangs_enabled = command_bar_prefs::IsBangsEnabled(prefs);

  // A known `!bang` leads every other row; otherwise the calculator result or
  // a `*.new` shortcut does.
  std::optional<CommandBarSuggestion> answer = BuildCommandBarBangRow(
      input, {.enabled = bangs_enabled, .german_labels = german_labels});
  if (answer.has_value()) {
    // The local favicon database only: a bang asks no site before Return.
    answer->icon =
        GetOrRequestFavicon(answer->destination_url->GetWithEmptyPath());
  } else {
    answer = BuildCommandBarQuickAnswer(
        input,
        {.calculator_enabled = command_bar_prefs::IsCalculatorEnabled(prefs),
         .new_document_shortcuts_enabled =
             command_bar_prefs::IsNewDocumentShortcutsEnabled(prefs),
         .german_labels = german_labels});
  }

  const bool search_first = command_bar_prefs::IsSearchFirst(prefs);
  if (search_first) {
    suggestions = ApplySearchFirst(
        std::move(suggestions),
        BuildForcedSearchRow(input,
                             execution_adapter_->GetDefaultSearchEngineName(),
                             german_labels),
        input);
  }

  // Bang syntax, known or not, is never sent to the suggest service or DNS
  // while it is typed.
  const bool allow_web_requests =
      !bangs_enabled || !LooksLikeCommandBarBang(input);
  suggestions = AddWebSuggestions(input, std::move(suggestions),
                                  allow_web_requests);
  if (view_ && view_->disposition() == CommandBarDisposition::kNewForegroundTab &&
      !answer && !search_first && allow_web_requests &&
      execution_adapter_->GetInputKind(input) == CommandInputKind::kLocalOrSearch) {
    PreferKnownSiteHome(input, german_labels, suggestions);
  }
  return AddCommandBarQuickAnswer(std::move(answer), std::move(suggestions));
}

}  // namespace ahoi
