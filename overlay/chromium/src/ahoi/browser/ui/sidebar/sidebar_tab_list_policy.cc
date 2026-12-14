// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_list_policy.h"

#include <set>

namespace ahoi::sidebar {

bool CloseAllNeedsConfirmation(size_t temporary_tab_count, bool confirmed) {
  return !confirmed && temporary_tab_count >= kCloseAllConfirmThreshold;
}

MuteAllAction DecideMuteAll(size_t unmuted_tab_count, size_t muted_tab_count) {
  if (unmuted_tab_count > 0) {
    return MuteAllAction::kMuteAll;
  }
  return muted_tab_count > 0 ? MuteAllAction::kUnmuteAll
                             : MuteAllAction::kNone;
}

std::vector<size_t> FindDuplicatePageIndices(const std::vector<GURL>& urls) {
  std::vector<size_t> duplicates;
  std::set<GURL> seen;
  for (size_t i = 0; i < urls.size(); ++i) {
    if (urls[i].is_valid() && !seen.insert(urls[i]).second) {
      duplicates.push_back(i);
    }
  }
  return duplicates;
}

std::u16string JoinMarkdownList(const std::vector<std::u16string>& links) {
  std::u16string list;
  for (const std::u16string& link : links) {
    list += u"- " + link + u"\n";
  }
  return list;
}

}  // namespace ahoi::sidebar
