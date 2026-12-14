// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_POLICY_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_POLICY_H_

#include <cstddef>
#include <string>
#include <vector>

#include "url/gurl.h"

namespace ahoi::sidebar {

// #78 P228: "Close all" asks first from this many temporary tabs on.
inline constexpr size_t kCloseAllConfirmThreshold = 10;

bool CloseAllNeedsConfirmation(size_t temporary_tab_count, bool confirmed);

// #78 P259: one command for the whole window. While any tab can still make
// sound it mutes every tab; once all are muted it turns sound back on.
enum class MuteAllAction {
  kNone,
  kMuteAll,
  kUnmuteAll,
};
MuteAllAction DecideMuteAll(size_t unmuted_tab_count, size_t muted_tab_count);

// #78 R04: indices of saved pages whose address already appeared earlier in
// tree order. The first occurrence stays; invalid addresses never match.
std::vector<size_t> FindDuplicatePageIndices(const std::vector<GURL>& urls);

// #78 P278: one "- " list item per already formatted Markdown link.
std::u16string JoinMarkdownList(const std::vector<std::u16string>& links);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_POLICY_H_
