// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_SIDEBAR_MIRROR_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_SIDEBAR_MIRROR_H_

#include <vector>

#include "ahoi/browser/importer/arc/arc_import_types.h"
#include "base/time/time.h"

namespace ahoi::importer::arc {

// Result of mirroring one Arc snapshot into the live Ahoi tree. The mirror is
// deliberately one-way: Arc wins for every shared Workspace, while Workspaces
// that were never mirror-owned and open temporary pages stay untouched.
struct ArcSidebarMirrorResult {
  ArcImportStatus status = ArcImportStatus::kTransactionFailed;
  tab_tree::TabTreeSnapshot snapshot;
  // Workspaces the next pass may still manage. Deferred removals stay here
  // until their open pages are closed.
  std::vector<base::Uuid> owned_workspace_ids;
  bool changed = false;
  size_t added_workspaces = 0;
  size_t updated_workspaces = 0;
  size_t removed_workspaces = 0;
  size_t deferred_workspaces = 0;
  size_t added_nodes = 0;
  size_t updated_nodes = 0;
  size_t removed_nodes = 0;
};

// Builds a complete replacement snapshot from `current` and one parsed Arc
// plan. Existing mirror-owned rows are overwritten with the Arc presentation;
// temporary (open, unsaved) pages are preserved. Only an in-memory validation
// store sees the result before SessionBridge applies it.
ArcSidebarMirrorResult BuildArcSidebarMirrorSnapshot(
    const tab_tree::TabTreeSnapshot& current,
    const ArcImportPlan& plan,
    const std::vector<base::Uuid>& owned_workspace_ids,
    base::Time now);

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_SIDEBAR_MIRROR_H_
