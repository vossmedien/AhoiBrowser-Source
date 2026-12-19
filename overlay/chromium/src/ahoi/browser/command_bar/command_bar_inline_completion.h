// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_INLINE_COMPLETION_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_INLINE_COMPLETION_H_

#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"

namespace ahoi {

// Inline completion while typing (ARDIA comparison P374). The bar appends the
// rest of the most likely address to the typed text and selects it, so the
// next keystroke replaces it and Backspace removes it. Only local rows
// (open tabs, saved pages, history and Chromium bookmarks) are candidates;
// completing never sends anything.

// Whether the edit from `previous_typed` to `current` may show a completion:
// exactly one character was typed at the end with the caret there. Deleting,
// pasting and editing in the middle never complete, so Backspace on a shown
// completion takes it back instead of offering it again.
bool ShouldOfferInlineCompletion(std::u16string_view previous_typed,
                                 std::u16string_view current,
                                 bool caret_at_end_without_selection);

// Make the known site's origin the first Return target and leave its
// matching subpage directly below it for Tab. Call after merging web rows.
void PreferKnownSiteHome(std::u16string_view input,
                         bool german,
                         std::vector<CommandBarSuggestion>& rows);

// The text to append to `typed`, from the first (highest ranked) local page
// row of `rows` whose address starts with it, ignoring case. While `typed`
// has no "/" after the host the completion ends at the host ("git" →
// "hub.com"); with one it runs to the full path ("github.com/a" →
// "nthropics"). A leading "www." or scheme counts only when typed. Empty
// when nothing matches or `typed` is no address prefix (spaces, `!bang`,
// local scope prefixes).
std::u16string ComputeInlineCompletion(
    std::u16string_view typed,
    const std::vector<CommandBarSuggestion>& rows);

// `text` without a trailing shown `completion`: what the user typed.
std::u16string_view TextWithoutInlineCompletion(std::u16string_view text,
                                                std::u16string_view completion);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_INLINE_COMPLETION_H_
