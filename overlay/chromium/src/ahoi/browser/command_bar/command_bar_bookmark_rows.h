// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BOOKMARK_ROWS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BOOKMARK_ROWS_H_

#include <cstddef>
#include <string>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "url/gurl.h"

namespace ahoi {

// Chromium bookmarks as their own result type (ARDIA comparison P372/P496).
// The controller reads matches from the profile's native BookmarkModel; this
// file only turns them into rows and ranks them among the local results.

// A snapshot of one matching bookmark, never a retained BookmarkNode.
struct CommandBarBookmarkMatch {
  std::u16string title;
  GURL url;
};

// kBookmark rows for http(s) bookmarks without credentials, at most
// `max_rows`, one per address. Title falls back to the host; the subtitle is
// the domain, the trailing label names the row kind.
std::vector<CommandBarSuggestion> BuildBookmarkRows(
    const std::vector<CommandBarBookmarkMatch>& matches,
    bool german_labels,
    size_t max_rows);

// Places `bookmarks` among the ranked `local` rows: a bookmark replaces the
// history row of the same address in place, is left out when an open tab or
// saved page already shows that address, and otherwise comes before the
// first history row. The result has at most `max_rows` rows.
std::vector<CommandBarSuggestion> MergeBookmarkRows(
    std::vector<CommandBarSuggestion> local,
    std::vector<CommandBarSuggestion> bookmarks,
    size_t max_rows);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BOOKMARK_ROWS_H_
