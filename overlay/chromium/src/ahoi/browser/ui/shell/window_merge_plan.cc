// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_merge_plan.h"

#include <algorithm>

namespace ahoi::window_merge {

std::vector<int> WindowsToMerge(int target_id,
                                const std::vector<MergeWindow>& windows) {
  const auto target = std::ranges::find(windows, target_id, &MergeWindow::id);
  if (target == windows.end() || !target->is_normal || target->is_closing) {
    return {};
  }
  std::vector<int> sources;
  for (const MergeWindow& window : windows) {
    if (window.id != target_id && window.is_normal && window.same_profile &&
        !window.is_closing && !window.is_hidden) {
      sources.push_back(window.id);
    }
  }
  return sources;
}

}  // namespace ahoi::window_merge
