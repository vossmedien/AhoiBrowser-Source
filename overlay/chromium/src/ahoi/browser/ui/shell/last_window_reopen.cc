// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/last_window_reopen.h"

namespace ahoi::last_window {

ReopenTracker::ReopenTracker() = default;
ReopenTracker::~ReopenTracker() = default;

void ReopenTracker::OnWindowClosed(const base::FilePath& profile_path,
                                   bool was_last_window,
                                   std::optional<int32_t> restore_entry_id,
                                   bool quitting) {
  if (profile_path.empty() || !was_last_window) {
    return;
  }
  if (quitting || !restore_entry_id) {
    // An older offer would now restore a window other than the one the user
    // just closed.
    pending_.erase(profile_path);
    return;
  }
  pending_.insert_or_assign(profile_path, *restore_entry_id);
}

void ReopenTracker::OnWindowOpened(const base::FilePath& profile_path) {
  pending_.erase(profile_path);
}

std::optional<int32_t> ReopenTracker::ConsumeRestoreOnReopen(
    const base::FilePath& profile_path) {
  const auto it = pending_.find(profile_path);
  if (it == pending_.end()) {
    return std::nullopt;
  }
  const int32_t entry_id = it->second;
  pending_.erase(it);
  return entry_id;
}

}  // namespace ahoi::last_window
