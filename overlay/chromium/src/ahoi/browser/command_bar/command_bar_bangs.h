// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BANGS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BANGS_H_

#include <optional>
#include <string_view>

#include "ahoi/browser/command_bar/command_bar_types.h"

namespace ahoi {

// `!bangs` (ARDIA comparison P384): "!w Ostsee" searches Wikipedia for
// "Ostsee" directly. The bang may stand first or last. Bangs resolve locally
// from Ahoi's own small catalog in command_bar_bangs.cc: typing sends
// nothing, only Return opens the site's search. An unknown bang is ordinary
// text and goes to the default engine like any other query.

struct CommandBarBangOptions {
  // The "!bangs" switch (command_bar_prefs.h); off, no bang resolves.
  bool enabled = true;
  // The UI language is German: labels and the Wikipedia language follow it.
  bool german_labels = false;
};

// The row for a known bang in `input`: kBang, its destination the site's
// search for the remaining words (or the site itself without words), the
// default row. std::nullopt without a known bang or when switched off.
std::optional<CommandBarSuggestion> BuildCommandBarBangRow(
    std::u16string_view input,
    const CommandBarBangOptions& options);

// Whether `input` starts or ends with bang syntax ("!" and letters or
// digits), known or not, or is just a "!". The bar then asks no web service
// and no DNS about the text while it is typed, so a half-typed or mistyped
// bang never leaves the device before Return.
bool LooksLikeCommandBarBang(std::u16string_view input);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_BANGS_H_
