// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_service.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_backup.h"
#include "ahoi/browser/importer/arc/arc_import_commit_support.h"
#include "ahoi/browser/importer/arc/arc_import_discovery.h"
#include "ahoi/browser/importer/arc/arc_import_navigation_barrier.h"
#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "ahoi/browser/importer/arc/arc_import_prefs.h"
#include "ahoi/browser/importer/arc/arc_import_profile_mapping.h"
#include "ahoi/browser/importer/arc/arc_import_recovery.h"
#include "ahoi/browser/importer/arc/arc_import_service_internal.h"
#include "ahoi/browser/importer/arc/arc_import_snapshot.h"
#include "ahoi/browser/importer/arc/arc_import_transaction_key.h"
#include "ahoi/browser/importer/arc/arc_import_tree_fingerprint.h"
#include "ahoi/browser/importer/arc/arc_split_receipt.h"
#include "ahoi/browser/importer/arc/arc_split_runtime.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"

namespace ahoi::importer::arc {

namespace {

bool IsCommittedSelection(
    const std::optional<ArcImportCommittedState>& committed,
    const std::string& snapshot_token,
    const std::string& selection_fingerprint) {
  return IsCommittedSource(committed, snapshot_token) &&
         committed->selection_fingerprint == selection_fingerprint;
}

}  // namespace

void ArcImportService::OnCommitSourceValidated(
    std::string snapshot_token,
    ArcConflictResolution conflict_resolution,
    ArcImportSelection selection,
    base::WeakPtr<BrowserWindowInterface> browser,
    ArcImportCommitCallback callback,
    ArcImportStatus validation_status) {
  ArcImportCommitResult result;
  if (validation_status != ArcImportStatus::kOk || !profile_ ||
      !session_bridge_ || !session_bridge_->is_ready() || !browser ||
      browser->GetProfile() != profile_ || !pending_plan_ || !pending_source_ ||
      !IsValidArcImportSelection(selection, *pending_source_) ||
      !IsValidArcSeparatedProfiles(*pending_plan_,
                                   selection.separated_arc_profiles) ||
      selection.folders_as_workspaces !=
          pending_plan_->options.folders_as_workspaces ||
      snapshot_token != pending_snapshot_token_) {
    operation_in_progress_ = false;
    result.status = validation_status == ArcImportStatus::kOk
                        ? ArcImportStatus::kStalePreview
                        : validation_status;
    std::move(callback).Run(std::move(result));
    return;
  }

  if (!selection.import_sidebar) {
    auto context = std::make_unique<CommitContext>();
    context->callback = std::move(callback);
    context->result.status = ArcImportStatus::kNoChanges;
    context->selected_source =
        SelectArcImportBrowserProfiles(*pending_source_, selection);
    context->snapshot_hash = std::move(snapshot_token);
    context->import_sidebar = false;
    context->import_history = selection.import_history;
    context->separated_arc_profiles = selection.separated_arc_profiles;
    HistoryFinishCommit(std::move(context));
    return;
  }

  // WS-ISO-10: separated Arc profiles leave the main plan here; their
  // Workspaces are created only after this transaction succeeded.
  ArcProfileMapping mapping = MapArcImportPlanByProfile(
      SelectArcImportCategories(*pending_plan_, selection),
      selection.separated_arc_profiles);
  ArcImportPlan selected_plan = std::move(mapping.main_plan);
  tab_tree::TabTreeSnapshot current;
  if (!session_bridge_->ExportTabTreeSnapshot(&current)) {
    operation_in_progress_ = false;
    std::move(callback).Run(std::move(result));
    return;
  }
  if (selection.import_sidebar &&
      conflict_resolution == ArcConflictResolution::kReplace &&
      pending_destination_fingerprint_ !=
          ComputeArcImportTreeFingerprint(current)) {
    operation_in_progress_ = false;
    result.status = ArcImportStatus::kStalePreview;
    std::move(callback).Run(std::move(result));
    return;
  }
  const std::string selection_fingerprint =
      ComputeArcImportSelectionFingerprint(
          {.import_sidebar = selection.import_sidebar,
           .reconstruct_splits = selection.reconstruct_splits,
           .folders_as_workspaces = selection.folders_as_workspaces,
           .conflict_resolution = conflict_resolution,
           .selected_browser_profiles = selection.selected_browser_profiles,
           .separated_arc_profiles = selection.separated_arc_profiles});
  const std::string idempotency_key =
      ComputeArcImportIdempotencyKey(snapshot_token, selection_fingerprint);
  if (IsCommittedSelection(committed_journal_state_, snapshot_token,
                           selection_fingerprint)) {
    // The source and the durable successful selection were revalidated above.
    // Replaying that transaction is not authority to overwrite later local
    // edits, recreate closed/deleted pages or reconstruct changed split state.
    // No backup, tree/session flush, marker replacement or native action runs.
    // Separated Workspaces are looked up by identity: an existing one is
    // reported as such, a missing one (deleted, or its creation failed) is
    // created again, never duplicated.
    auto context = std::make_unique<CommitContext>();
    context->callback = std::move(callback);
    context->result.status = ArcImportStatus::kNoChanges;
    context->selected_source =
        SelectArcImportBrowserProfiles(*pending_source_, selection);
    context->snapshot_hash = std::move(snapshot_token);
    context->import_history = selection.import_history;
    context->separated_arc_profiles = selection.separated_arc_profiles;
    context->separated = std::move(mapping.separated);
    FinishWithSeparatedWorkspaces(std::move(context));
    return;
  }
  ArcImportMergeResult merge =
      MergeArcImportPlan(current, selected_plan, conflict_resolution);
  result.status = merge.status;
  result.renamed_workspace_count = merge.renamed_workspace_count;
  result.skipped_workspace_count = merge.skipped_workspace_count;
  result.merged_workspace_count = merge.merged_workspace_count;
  if (merge.status != ArcImportStatus::kOk &&
      merge.status != ArcImportStatus::kNoChanges) {
    operation_in_progress_ = false;
    std::move(callback).Run(std::move(result));
    return;
  }
  if (!merge.merged_tree || !merge.applied_plan) {
    operation_in_progress_ = false;
    result.status = ArcImportStatus::kTransactionFailed;
    std::move(callback).Run(std::move(result));
    return;
  }
  result.stats = merge.applied_plan->stats;

  auto context = std::make_unique<CommitContext>();
  context->callback = std::move(callback);
  context->result = result;
  context->browser = std::move(browser);
  context->selected_source =
      SelectArcImportBrowserProfiles(*pending_source_, selection);
  context->import_history = selection.import_history;
  context->separated_arc_profiles = selection.separated_arc_profiles;
  context->tree_changed = merge.status == ArcImportStatus::kOk;
  context->merged_tree = std::move(merge.merged_tree);
  context->previous_tree = std::move(current);
  context->snapshot_hash = std::move(snapshot_token);
  context->selection_fingerprint = selection_fingerprint;
  context->idempotency_key = idempotency_key;
  context->separated = std::move(mapping.separated);
  context->prepared.previous_committed = committed_journal_state_;
  // Runtime work must always consume the merge result. In particular, a
  // kMerge replay can be a tree no-op while its split descriptors and member
  // nodes still need the existing target workspace ID selected by the merge.
  context->runtime_plan = std::move(*merge.applied_plan);

  if (!context->runtime_plan.splits.empty()) {
    context->prepared.expected_native_structure_sha256 =
        ComputeArcSplitStructureFingerprint(context->runtime_plan);
    std::set<std::string> native_member_ids;
    for (const ArcSplitDescriptor& split : context->runtime_plan.splits) {
      for (const base::Uuid& member_id : split.member_node_ids) {
        native_member_ids.insert(member_id.AsLowercaseString());
      }
    }
    context->prepared.native_member_ids.assign(native_member_ids.begin(),
                                               native_member_ids.end());
    if (context->prepared.expected_native_structure_sha256.empty() ||
        context->prepared.native_member_ids.empty()) {
      operation_in_progress_ = false;
      context->result.status = ArcImportStatus::kRuntimeFailed;
      std::move(context->callback).Run(std::move(context->result));
      return;
    }
  }

  if (!context->tree_changed && context->runtime_plan.splits.empty()) {
    session_bridge_->FlushPersistenceForBackup(
        base::BindOnce(&ArcImportService::OnCommittedPersistenceFlushed,
                       weak_factory_.GetWeakPtr(), std::move(context)));
    return;
  }
  session_bridge_->FlushPersistenceForBackup(
      base::BindOnce(&ArcImportService::OnPersistenceFlushedBeforeBackup,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

}  // namespace ahoi::importer::arc
