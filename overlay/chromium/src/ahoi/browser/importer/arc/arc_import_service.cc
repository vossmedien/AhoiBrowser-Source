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

bool IsCommittedSource(const std::optional<ArcImportCommittedState>& committed,
                       const std::string& snapshot_token) {
  return committed && committed->snapshot_hash == snapshot_token &&
         committed->idempotency_key ==
             ComputeArcImportIdempotencyKey(snapshot_token,
                                            committed->selection_fingerprint);
}

bool IsCommittedSelection(
    const std::optional<ArcImportCommittedState>& committed,
    const std::string& snapshot_token,
    const std::string& selection_fingerprint) {
  return IsCommittedSource(committed, snapshot_token) &&
         committed->selection_fingerprint == selection_fingerprint;
}

}  // namespace

ArcImportService::DiscoveryResult ArcImportService::DiscoverImport(
    const base::FilePath& profile_path,
    ArcImportPlanOptions options) {
  return DiscoverImportForMirror(profile_path, options,
                                 /*allow_running_source=*/false,
                                 /*application_verified=*/false, std::nullopt);
}

ArcImportService::DiscoveryResult ArcImportService::DiscoverImportForMirror(
    const base::FilePath& profile_path,
    ArcImportPlanOptions options,
    bool allow_running_source,
    bool application_verified,
    std::optional<std::set<base::Uuid>> layout_candidates) {
  DiscoveryResult result;
  const ArcImportJournalReadResult journal = ReadArcImportJournal(profile_path);
  if (journal.status != ArcImportStatus::kOk) {
    result.status = journal.status;
    return result;
  }
  if (journal.state == ArcImportJournalState::kPrepared) {
    result.status = ArcImportStatus::kRecoveryRequired;
    result.prepared = journal.prepared;
    return result;
  }
  result.committed = journal.committed;

  base::FilePath application_support_dir = GetArcE2ESourceDirectory();
  if (application_support_dir.empty()) {
    if (!application_verified) {
      const ArcApplicationState application = InspectDefaultArcApplication();
      if (!application.installed) {
        result.status = ArcImportStatus::kNotFound;
        return result;
      }
      if (!allow_running_source && application.running) {
        result.status = ArcImportStatus::kSourceInUse;
        result.arc_is_running = true;
        return result;
      }
    }
    if (!base::PathService::Get(base::DIR_APP_DATA, &application_support_dir)) {
      result.status = ArcImportStatus::kIoError;
      return result;
    }
  }
  const ArcDiscoveryResult discovery =
      DiscoverArcSourceAt(application_support_dir);
  if (discovery.status != ArcImportStatus::kOk || !discovery.source) {
    result.status = discovery.status;
    return result;
  }
  ArcSnapshotResult snapshot = CaptureArcSnapshot(*discovery.source);
  if (snapshot.status != ArcImportStatus::kOk || !snapshot.snapshot) {
    result.status = snapshot.status;
    return result;
  }
  result.snapshot_token = ArcImportSnapshotToken(*snapshot.snapshot);
  ArcParseResult parsed;
  if (layout_candidates) {
    options = ChooseMirrorLayout(*snapshot.snapshot, options, layout_candidates,
                                 &parsed);
  } else {
    parsed = ParseArcSnapshot(*snapshot.snapshot, options);
  }
  if (parsed.status != ArcImportStatus::kOk || !parsed.plan) {
    result.status = parsed.status;
    return result;
  }
  // The process-wide vnode scan is by far the most expensive discovery step.
  // Parse the immutable, generation-checked in-memory snapshot first, then
  // require the source to be closed before publishing a usable preview. Commit
  // and backup independently repeat both source-use and generation checks.
  // The continuous sidebar mirror deliberately reads a running Arc: its
  // snapshot stability checks reject a partially written generation.
  if (!allow_running_source && AreArcProfileFilesOpen(*discovery.source)) {
    result.status = ArcImportStatus::kSourceInUse;
    result.arc_is_running = true;
    return result;
  }
  result.status = ArcImportStatus::kOk;
  result.source = discovery.source;
  result.plan = std::move(parsed.plan);
  return result;
}

ArcImportService::ArcImportService(Profile* profile,
                                   SessionBridge* session_bridge)
    : profile_(profile), session_bridge_(session_bridge) {
  if (IsSidebarMirrorPrefRegistered() &&
      profile_->GetPrefs()->GetBoolean(kArcSidebarMirrorEnabledPref)) {
    StartSidebarMirror();
  }
}

ArcImportService::~ArcImportService() = default;

void ArcImportService::Shutdown() {
  StopSidebarMirror();
  navigation_barrier_.reset();
  history_runner_.reset();
  history_keep_alive_.reset();
  ++discovery_generation_;
  operation_in_progress_ = false;
  pending_plan_.reset();
  pending_source_.reset();
  pending_snapshot_token_.clear();
  pending_destination_fingerprint_.clear();
  committed_journal_state_.reset();
  weak_factory_.InvalidateWeakPtrs();
  session_bridge_ = nullptr;
  profile_ = nullptr;
  if (history_callback_) {
    std::move(history_callback_).Run(
        {.selected = true, .status = ArcImportStatus::kRecoveryRequired});
  }
  history_owns_operation_ = false;
}

void ArcImportService::DiscoverAndPreview(ArcImportPlanOptions options,
                                          ArcImportPreviewCallback callback) {
  if (!callback) {
    return;
  }
  if (!profile_ || !session_bridge_ || operation_in_progress_) {
    std::move(callback).Run({.status = ArcImportStatus::kTransactionFailed});
    return;
  }
  operation_in_progress_ = true;
  pending_plan_.reset();
  pending_source_.reset();
  pending_snapshot_token_.clear();
  pending_destination_fingerprint_.clear();
  const uint64_t generation = ++discovery_generation_;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ArcImportService::DiscoverImport, profile_->GetPath(),
                     options),
      base::BindOnce(&ArcImportService::OnDiscoveryComplete,
                     weak_factory_.GetWeakPtr(), generation,
                     std::move(callback)));
}

void ArcImportService::OnDiscoveryComplete(uint64_t generation,
                                           ArcImportPreviewCallback callback,
                                           DiscoveryResult result) {
  if (generation != discovery_generation_) {
    return;
  }
  if (result.prepared) {
    BeginPreparedRecovery(std::move(callback), std::move(*result.prepared));
    return;
  }
  if (!result.history_recovery_started) {
    RecoverHistoryBeforePreview(generation, std::move(callback),
                                std::move(result));
    return;
  }
  operation_in_progress_ = false;
  ArcImportPreview preview{.status = result.status};
  preview.arc_is_running = result.arc_is_running;
  preview.history_available = result.history_available;
  preview.folders_as_workspaces =
      result.plan && result.plan->options.folders_as_workspaces;
  if (result.status != ArcImportStatus::kOk || !result.plan || !result.source ||
      !session_bridge_ || !session_bridge_->is_ready()) {
    if (result.status == ArcImportStatus::kOk) {
      preview.status = ArcImportStatus::kTransactionFailed;
    }
    std::move(callback).Run(std::move(preview));
    return;
  }

  tab_tree::TabTreeSnapshot current;
  if (!session_bridge_->ExportTabTreeSnapshot(&current)) {
    preview.status = ArcImportStatus::kTransactionFailed;
    std::move(callback).Run(std::move(preview));
    return;
  }
  std::set<std::u16string> existing_names;
  std::set<base::Uuid> existing_ids;
  for (const tab_tree::Workspace& workspace : current.workspaces) {
    if (!workspace.tombstone) {
      existing_names.insert(workspace.name);
      existing_ids.insert(workspace.id);
    }
  }
  for (const tab_tree::Workspace& workspace : result.plan->tree.workspaces) {
    preview.target_workspace_names.push_back(workspace.name);
    if (!existing_ids.contains(workspace.id) &&
        existing_names.contains(workspace.name)) {
      ++preview.conflicting_workspace_count;
    }
  }
  for (const ArcBrowserProfile& profile : result.source->browser_profiles) {
    preview.available_browser_profiles.push_back(profile.directory_name);
  }
  // WS-ISO-10: Arc profiles the user can import as separated Workspaces.
  const std::vector<session::IsolatedProfileEntry> separated_entries =
      session::GetOpenableIsolatedWorkspaces();
  for (const ArcImportProfileSpaces& arc_profile : result.plan->arc_profiles) {
    const base::Uuid separated_id =
        ArcSeparatedWorkspaceId(arc_profile.directory_name);
    preview.arc_profiles.push_back(
        {.directory_name = arc_profile.directory_name,
         .space_count = arc_profile.space_titles.size(),
         .separated_workspace_name = ArcSeparatedWorkspaceName(arc_profile),
         .already_separated = std::ranges::any_of(
             separated_entries,
             [&separated_id](const session::IsolatedProfileEntry& entry) {
               return entry.workspace_id == separated_id;
             })});
  }
  if (IsCommittedSource(result.committed, result.snapshot_token)) {
    // Successfully imported pages can subsequently navigate, move or be
    // renamed. Discovery has no confirmed selection yet, so it must not
    // reject those local changes as a merge conflict or claim a selection
    // no-op. Keep source category counts: the UI derives its Split checkbox
    // availability/default from them. Commit compares the exact selected key.
    preview.stats = result.plan->stats;
  } else {
    const ArcImportMergeResult idempotence = MergeArcImportPlan(
        current, *result.plan, ArcConflictResolution::kRename);
    if (idempotence.status != ArcImportStatus::kOk &&
        idempotence.status != ArcImportStatus::kNoChanges) {
      preview.status = idempotence.status;
      std::move(callback).Run(std::move(preview));
      return;
    }
    preview.stats = idempotence.applied_plan ? idempotence.applied_plan->stats
                                             : ArcImportStats();
  }
  preview.snapshot_token = result.snapshot_token;
  committed_journal_state_ = std::move(result.committed);
  pending_snapshot_token_ = result.snapshot_token;
  pending_destination_fingerprint_ =
      ComputeArcImportTreeFingerprint(current);
  pending_source_ = std::move(result.source);
  pending_plan_ = std::move(result.plan);
  std::move(callback).Run(std::move(preview));
}

void ArcImportService::Commit(std::string snapshot_token,
                              ArcConflictResolution conflict_resolution,
                              ArcImportSelection selection,
                              BrowserWindowInterface* browser,
                              ArcImportCommitCallback callback) {
  ArcImportCommitResult result;
  if (!callback) {
    return;
  }
  if (pending_plan_ && selection.folders_as_workspaces !=
                           pending_plan_->options.folders_as_workspaces) {
    // The displayed preview was built for the other layout.
    result.status = ArcImportStatus::kStalePreview;
    std::move(callback).Run(std::move(result));
    return;
  }
  if (!profile_ || !session_bridge_ || !session_bridge_->is_ready() ||
      operation_in_progress_ || !browser || !pending_plan_ ||
      !pending_source_ || browser->GetProfile() != profile_ ||
      !IsValidArcImportSelection(selection, *pending_source_) ||
      !IsValidArcSeparatedProfiles(*pending_plan_,
                                   selection.separated_arc_profiles) ||
      snapshot_token.empty() || snapshot_token != pending_snapshot_token_) {
    result.status = snapshot_token == pending_snapshot_token_
                        ? ArcImportStatus::kTransactionFailed
                        : ArcImportStatus::kStalePreview;
    std::move(callback).Run(std::move(result));
    return;
  }
  operation_in_progress_ = true;
  const std::string validation_token = snapshot_token;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](base::FilePath profile_path, ArcSource source,
             std::string snapshot_token,
             std::optional<ArcImportCommittedState> expected_committed) {
            const ArcImportStatus status = ValidateArcImportCommitSource(
                profile_path, source, snapshot_token);
            if (status != ArcImportStatus::kOk) {
              return status;
            }
            // A no-op must use the current durable marker, not a stale
            // discovery cache. Source checks above still apply to every retry.
            const auto journal = ReadArcImportJournal(profile_path);
            if (journal.status != ArcImportStatus::kOk) {
              return journal.status;
            }
            if (journal.state == ArcImportJournalState::kPrepared) {
              return ArcImportStatus::kRecoveryRequired;
            }
            return journal.committed == expected_committed
                       ? ArcImportStatus::kOk
                       : ArcImportStatus::kStalePreview;
          },
          profile_->GetPath(), *pending_source_, validation_token,
          committed_journal_state_),
      base::BindOnce(&ArcImportService::OnCommitSourceValidated,
                     weak_factory_.GetWeakPtr(), std::move(snapshot_token),
                     conflict_resolution, std::move(selection),
                     browser->GetWeakPtr(), std::move(callback)));
}

void ArcImportService::OnPersistenceFlushedBeforeBackup(
    std::unique_ptr<CommitContext> context,
    bool persistence_flushed) {
  if (!persistence_flushed || !profile_) {
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kBackupError;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&CreateArcImportBackup, profile_->GetPath(),
                     context->selected_source, context->snapshot_hash),
      base::BindOnce(&ArcImportService::OnBackupComplete,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

void ArcImportService::OnBackupComplete(std::unique_ptr<CommitContext> context,
                                        ArcImportBackupResult backup) {
  if (backup.status != ArcImportStatus::kOk || !profile_ ||
      backup.backup_identifier.empty() || backup.manifest_sha256.empty()) {
    operation_in_progress_ = false;
    context->result.status = backup.status;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  context->prepared.transaction_id =
      base::Uuid::GenerateRandomV4().AsLowercaseString();
  context->prepared.snapshot_hash = context->snapshot_hash;
  context->prepared.selection_fingerprint = context->selection_fingerprint;
  context->prepared.idempotency_key = context->idempotency_key;
  context->prepared.backup_identifier = std::move(backup.backup_identifier);
  context->prepared.manifest_sha256 = std::move(backup.manifest_sha256);
  context->prepared.affected_ids = ArcImportAffectedIds(context->runtime_plan);
  context->prepared.runtime_mutation_planned =
      !context->runtime_plan.splits.empty();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&VerifyAndLoadArcImportBackup, profile_->GetPath(),
                     context->prepared.backup_identifier,
                     context->prepared.manifest_sha256,
                     context->prepared.snapshot_hash),
      base::BindOnce(&ArcImportService::OnBackupVerified,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

void ArcImportService::OnBackupVerified(
    std::unique_ptr<CommitContext> context,
    ArcImportBackupRecoveryResult recovery) {
  tab_tree::TabTreeSnapshot live;
  if (recovery.status != ArcImportStatus::kOk || !recovery.previous_tree ||
      !session_bridge_ || !session_bridge_->is_ready() ||
      !session_bridge_->ExportTabTreeSnapshot(&live) ||
      live != context->previous_tree ||
      *recovery.previous_tree != context->previous_tree || !profile_ ||
      (context->tree_changed && !context->merged_tree)) {
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kBackupError;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  context->previous_tree = std::move(*recovery.previous_tree);
  tab_tree::TabTreeSnapshot expected_tree =
      context->tree_changed ? *context->merged_tree : context->previous_tree;
  auto fingerprint_task = base::BindOnce(
      [](tab_tree::TabTreeSnapshot previous,
         tab_tree::TabTreeSnapshot expected) {
        return std::array<std::string, 2>{
            ComputeArcImportTreeFingerprint(previous),
            ComputeArcImportTreeFingerprint(expected)};
      },
      context->previous_tree, std::move(expected_tree));
  auto fingerprint_reply = base::BindOnce(
      &ArcImportService::OnPreparedTreeFingerprintsComputed,
      weak_factory_.GetWeakPtr(), std::move(context), std::move(live));
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      std::move(fingerprint_task), std::move(fingerprint_reply));
}

void ArcImportService::OnPreparedTreeFingerprintsComputed(
    std::unique_ptr<CommitContext> context,
    tab_tree::TabTreeSnapshot fingerprint_start_tree,
    std::array<std::string, 2> fingerprints) {
  // Bind the prepared record only if no local/sync mutation crossed the
  // fingerprint worker boundary.
  tab_tree::TabTreeSnapshot live;
  if (!profile_ || !session_bridge_ || !session_bridge_->is_ready() ||
      !session_bridge_->ExportTabTreeSnapshot(&live) ||
      live != fingerprint_start_tree || live != context->previous_tree ||
      !IsArcImportTreeFingerprint(fingerprints[0]) ||
      !IsArcImportTreeFingerprint(fingerprints[1])) {
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kStalePreview;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  context->prepared.previous_tree_sha256 = std::move(fingerprints[0]);
  context->prepared.expected_tree_sha256 = std::move(fingerprints[1]);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&WriteArcImportPreparedJournal, profile_->GetPath(),
                     context->prepared),
      base::BindOnce(&ArcImportService::OnPreparedJournalWritten,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

void ArcImportService::OnPreparedJournalWritten(
    std::unique_ptr<CommitContext> context,
    bool journal_written) {
  if (!journal_written || !session_bridge_ || !session_bridge_->is_ready()) {
    AbortPreparedAndFinish(std::move(context), ArcImportStatus::kJournalError);
    return;
  }
  tab_tree::TabTreeSnapshot live;
  if (!session_bridge_->ExportTabTreeSnapshot(&live)) {
    AbortPreparedAndFinish(std::move(context),
                           ArcImportStatus::kTransactionFailed);
    return;
  }
  if (live != context->previous_tree) {
    // Preserve a newer tree mutation crossed by the journal worker boundary.
    AbortPreparedAndFinish(std::move(context), ArcImportStatus::kStalePreview);
    return;
  }
  if (context->tree_changed &&
      (!context->merged_tree ||
       session_bridge_->ApplySyncedTabTreeSnapshot(*context->merged_tree) !=
           tab_tree::TabTreeStore::Result::kOk)) {
    RollbackAndFinish(std::move(context), ArcImportStatus::kTransactionFailed);
    return;
  }
  session_bridge_->FlushPersistenceForBackup(
      base::BindOnce(&ArcImportService::OnPreparedTreeFlushed,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

void ArcImportService::AbortPreparedAndFinish(
    std::unique_ptr<CommitContext> context,
    ArcImportStatus failure_status) {
  if (!profile_) {
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kRecoveryRequired;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&RestoreArcImportJournalAfterRollback, profile_->GetPath(),
                     context->prepared.previous_committed),
      base::BindOnce(&ArcImportService::FinishRollbackJournal,
                     weak_factory_.GetWeakPtr(), std::move(context),
                     failure_status));
}

void ArcImportService::RollbackAndFinish(std::unique_ptr<CommitContext> context,
                                         ArcImportStatus failure_status) {
  if (context->runtime_started) {
    // Native split state cannot be compensated by restoring only the Ahoi
    // tree. Preserve both live stores and retain a durable manual gate.
    MarkManualRecoveryAndFinish(std::move(context));
    return;
  }
  tab_tree::TabTreeSnapshot live;
  if (!session_bridge_ || !session_bridge_->ExportTabTreeSnapshot(&live)) {
    MarkManualRecoveryAndFinish(std::move(context));
    return;
  }
  const bool importer_owned_tree =
      live == context->previous_tree ||
      (context->tree_changed && context->merged_tree &&
       live == *context->merged_tree);
  if (!importer_owned_tree ||
      (live != context->previous_tree &&
       session_bridge_->ApplySyncedTabTreeSnapshot(context->previous_tree) !=
           tab_tree::TabTreeStore::Result::kOk)) {
    MarkManualRecoveryAndFinish(std::move(context));
    return;
  }
  CloseArcImportRuntimeTabs(std::move(context->opened_tabs));
  session_bridge_->FlushPersistenceForBackup(base::BindOnce(
      &ArcImportService::FinishRollback, weak_factory_.GetWeakPtr(),
      std::move(context), failure_status));
}

void ArcImportService::MarkManualRecoveryAndFinish(
    std::unique_ptr<CommitContext> context) {
  if (!context->runtime_started) {
    CloseArcImportRuntimeTabs(std::move(context->opened_tabs));
  }
  context->prepared.phase = ArcImportPreparedPhase::kManualRecoveryRequired;
  if (!profile_) {
    FinishRecoveryRequired(std::move(context), false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&WriteArcImportPreparedJournal, profile_->GetPath(),
                     context->prepared),
      base::BindOnce(&ArcImportService::FinishRecoveryRequired,
                     weak_factory_.GetWeakPtr(), std::move(context)));
}

void ArcImportService::FinishRecoveryRequired(
    std::unique_ptr<CommitContext> context,
    bool /*journal_written*/) {
  operation_in_progress_ = false;
  context->result.status = ArcImportStatus::kRecoveryRequired;
  std::move(context->callback).Run(std::move(context->result));
}

void ArcImportService::FinishRollback(std::unique_ptr<CommitContext> context,
                                      ArcImportStatus failure_status,
                                      bool persistence_flushed) {
  tab_tree::TabTreeSnapshot restored;
  if (!persistence_flushed || !session_bridge_ ||
      !session_bridge_->ExportTabTreeSnapshot(&restored) || !profile_) {
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kRecoveryRequired;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  if (restored != context->previous_tree) {
    MarkManualRecoveryAndFinish(std::move(context));
    return;
  }
  if (context->runtime_started) {
    // Existing native split regrouping cannot be exactly undone here.
    operation_in_progress_ = false;
    context->result.status = ArcImportStatus::kRecoveryRequired;
    std::move(context->callback).Run(std::move(context->result));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&RestoreArcImportJournalAfterRollback, profile_->GetPath(),
                     context->prepared.previous_committed),
      base::BindOnce(&ArcImportService::FinishRollbackJournal,
                     weak_factory_.GetWeakPtr(), std::move(context),
                     failure_status));
}

void ArcImportService::FinishRollbackJournal(
    std::unique_ptr<CommitContext> context,
    ArcImportStatus failure_status,
    bool journal_restored) {
  operation_in_progress_ = false;
  context->result.status =
      journal_restored ? failure_status : ArcImportStatus::kRecoveryRequired;
  std::move(context->callback).Run(std::move(context->result));
}

}  // namespace ahoi::importer::arc
