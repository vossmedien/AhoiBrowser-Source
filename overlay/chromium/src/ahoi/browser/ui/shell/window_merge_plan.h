// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WINDOW_MERGE_PLAN_H_
#define AHOI_BROWSER_UI_SHELL_WINDOW_MERGE_PLAN_H_

#include <vector>

namespace ahoi::window_merge {

// "Alle Fenster zusammenführen" (issue #81, P221) as a pure rule, free of
// Chromium UI types so it is unit-testable.
//
// Only windows that share the target's Profile take part. Fully separated
// Workspaces have their own Profile and incognito windows an off-the-record
// one, so neither is ever merged into a window of another Profile and no
// website session moves across that boundary (docs/PRODUCT_PRINCIPLES.md,
// "Workspace accounts"). Within one Profile every page keeps its WebContents
// and therefore its Workspace's website session.
struct MergeWindow {
  // Stable for the duration of one plan, e.g. the SessionID value.
  int id = 0;
  bool is_normal = false;
  bool same_profile = false;
  // Closing or scheduled for deletion.
  bool is_closing = false;
  // Hidden by a Workspace hand-over (session/isolated_workspace_directory.h).
  // The hand-over shows it again when the user switches back, so it keeps
  // its pages and is left out, like a minimized window is not.
  bool is_hidden = false;
};

// The windows whose pages move into `target_id`, in the given order. Empty
// when the target itself is not an open normal window.
std::vector<int> WindowsToMerge(int target_id,
                                const std::vector<MergeWindow>& windows);

}  // namespace ahoi::window_merge

#endif  // AHOI_BROWSER_UI_SHELL_WINDOW_MERGE_PLAN_H_
