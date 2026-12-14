// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_TYPES_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_TYPES_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "ui/base/models/image_model.h"

namespace ahoi {

// Cmd+L keeps navigation in the selected tab. Cmd+T does not create a blank
// tab up front; it commits into a new foreground tab only after the user
// accepts a command-bar result.
enum class CommandBarDisposition {
  kCurrentTab = 0,
  kNewForegroundTab = 1,
  // Shift+Return: preview the address over the active page (Link-Peek).
  kPeek = 2,
  // Option+Return: open the address as another pane beside the active page.
  kSplit = 3,
};

// What a Return with these modifiers asks for instead of the bar's own
// disposition: Shift previews, Option alone opens a split.
std::optional<CommandBarDisposition> ReturnKeyDisposition(bool shift_down,
                                                          bool alt_down);

// The shortcut of the open bar closes it and gives the page its focus back. The
// other shortcut replaces the bar with one for its own target, so Cmd+L then
// Cmd+T ends with an empty bar for a new tab instead of no bar.
inline bool ClosesOpenCommandBar(CommandBarDisposition open,
                                 CommandBarDisposition requested) {
  return open == requested;
}

enum class CommandBarSuggestionKind {
  kLocalItem = 0,
  kInputFallback = 1,
  kSiteSearchProvider = 2,
  kSiteSearch = 3,
  // Opt-in web suggestions from the default engine's suggest endpoint (see
  // command_bar_web_suggestions.h): a destination URL and a search query.
  kWebNavigation = 4,
  kWebQuery = 5,
  // A website guessed locally from the typed words whose host resolved in
  // DNS (command_bar_domain_guess.h). Never the Enter default.
  kWebGuessedSite = 6,
  // Direct answers from the typed text alone (command_bar_quick_answers.h):
  // Return copies the calculator result, or opens the `*.new` destination.
  kCalculatorResult = 7,
  kNewDocument = 8,
  // A Chromium bookmark of a regular profile (command_bar_bookmark_rows.h):
  // Return opens its http(s) destination.
  kBookmark = 9,
  // A `!bang` resolved locally from the typed text (command_bar_bangs.h):
  // Return opens the site's search; nothing is sent before that.
  kBang = 10,
  // The default engine's search for exactly the typed text, even when it
  // looks like an address (command_bar_search_rows.h).
  kForcedSearch = 11,
};

// The visual group a row belongs to. Without the opt-in web group every row
// is kNone and the list has no group headers.
enum class CommandBarSuggestionGroup {
  kNone = 0,
  // Website rows, the search for the typed text and the engine's queries.
  kWeb = 1,
  // Tabs, saved pages, history and commands below the web group.
  kLocal = 2,
};

// A snapshot of native search configuration, never a retained TemplateURL.
struct CommandBarSiteSearchProvider {
  std::u16string keyword;
  std::u16string name;
  std::string guid;

  bool operator==(const CommandBarSiteSearchProvider&) const = default;
};

// Exact keyword takes precedence over a provider-name match. Local scopes
// cannot enter website search. No provider configuration is changed here.
std::optional<CommandBarSiteSearchProvider> MatchSiteSearchProvider(
    std::u16string_view input,
    const std::vector<CommandBarSiteSearchProvider>& providers);

// Complete, presentation-ready suggestion. Local items come only from
// CommandService; the fallback is derived synchronously from the entered URL
// or the profile's native default/selected website search provider. Web rows
// exist only when the profile opted in to search suggestions.
struct CommandBarSuggestion {
  CommandBarSuggestionKind kind = CommandBarSuggestionKind::kLocalItem;
  std::u16string title;
  // Second line under the title (a domain or a relative visit time).
  std::u16string subtitle;
  // Quiet trailing label at the right edge (the row kind, an engine name or
  // a shortcut).
  std::u16string secondary_text;
  ui::ImageModel icon;
  std::optional<CommandItem> item;
  // Presentation state for a live open-tab result. This is deliberately
  // independent from the command bar's keyboard selection: the current tab
  // stays identifiable while the user hovers or moves through other results.
  bool is_active_tab = false;
  // Canonical destination used only for presentation-level de-duplication.
  // In particular, a typed URL fallback must not be shown next to a richer
  // open-tab, saved-page or history result for that same URL.
  std::optional<GURL> destination_url;
  std::optional<CommandBarSiteSearchProvider> site_search_provider;
  // The row Return accepts while the user has not moved the selection.
  bool is_default = false;
  CommandBarSuggestionGroup group = CommandBarSuggestionGroup::kNone;
  // Name of the default search engine on rows of the web group; the view's
  // group header names it ("Vorschläge von Google").
  std::u16string engine_name;

  bool operator==(const CommandBarSuggestion&) const = default;
};

// Preserves ranking order and keeps the first, richest suggestion for every
// canonical URL. Suggestions without a destination (commands, folders and
// search fallbacks) remain untouched.
std::vector<CommandBarSuggestion> DeduplicateSuggestionsByDestination(
    std::vector<CommandBarSuggestion> suggestions);

// Combines ranked local results with the action derived from the literal
// input. A syntactically complete URL is always the default action: an exact
// local destination may represent it (and can activate an existing tab), but
// unrelated fuzzy history matches never precede it. Search fallbacks remain
// the final action so local results keep their normal ranking.
std::vector<CommandBarSuggestion> MergeCommandBarSuggestions(
    std::vector<CommandBarSuggestion> local_suggestions,
    std::optional<CommandBarSuggestion> input_fallback,
    size_t max_suggestions);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_TYPES_H_
