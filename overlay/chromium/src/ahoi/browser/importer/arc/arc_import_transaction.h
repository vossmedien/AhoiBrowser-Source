// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_TRANSACTION_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_TRANSACTION_H_

#include <optional>

#include "ahoi/browser/importer/arc/arc_import_types.h"

namespace ahoi::importer::arc {

enum class ArcConflictResolution {
  kRename = 0,
  kSkip,
  kMerge,
  // Overwrites the rows of an earlier import that differ from Arc today with
  // the current Arc values. Only the Settings confirmation dialog selects it;
  // every other policy keeps those rows exactly as they are (E6, #132). New
  // workspace name collisions are renamed as with kRename.
  kReplace,
};

struct ArcImportMergeResult {
  ArcImportStatus status = ArcImportStatus::kTransactionFailed;
  std::optional<tab_tree::TabTreeSnapshot> merged_tree;
  // Carries exact add/dedup statistics while retaining every remapped folder
  // and member node required to reconstruct selected splits at runtime.
  std::optional<ArcImportPlan> applied_plan;
  size_t renamed_workspace_count = 0;
  size_t skipped_workspace_count = 0;
  size_t merged_workspace_count = 0;
  bool changed = false;
};

// Builds and validates a complete replacement snapshot without mutating the
// live profile. Nothing is ever removed. Rows with an Arc identity that match
// the plan count as already imported. Rows of an earlier import that differ
// from the plan (changed in Arc, or edited, moved or deleted in Ahoi) stay
// untouched and count as preserved, unless `kReplace` was confirmed; then they
// take the Arc values. New Arc rows follow their parent's local workspace;
// rows below a parent that is gone or deleted locally stay out. The returned
// snapshot is accepted by a fresh TabTreeStore before it can reach
// SessionBridge.
ArcImportMergeResult MergeArcImportPlan(
    const tab_tree::TabTreeSnapshot& current,
    const ArcImportPlan& import_plan,
    ArcConflictResolution conflict_resolution);

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_TRANSACTION_H_
