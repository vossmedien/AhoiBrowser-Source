// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ahoi/browser/importer/arc/arc_history_import_runner.h"
#include "ahoi/browser/importer/arc/arc_import_journal.h"
#include "ahoi/browser/importer/arc/arc_import_manual_recovery_plan.h"
#include "ahoi/browser/importer/arc/arc_import_profile_mapping.h"
#include "ahoi/browser/importer/arc/arc_import_transaction.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/keyed_service/core/keyed_service.h"

class BrowserWindowInterface;
class Profile;
class SessionID;
class ScopedProfileKeepAlive;

namespace sessions {
struct SessionWindow;
}

namespace ahoi {
class SessionBridge;
}

namespace ahoi::importer::arc {

struct ArcImportBackupRecoveryResult;
struct ArcImportBackupResult;
struct ArcSeparatedImportOutcome;
class ArcImportNavigationBarrier;

// ADR 0011 WS-ISO-10: an Arc profile that owns spaces and can be imported as
// one fully separated Workspace.
struct ArcImportPreviewArcProfile {
  std::string directory_name;
  size_t space_count = 0;
  // The name the separated Workspace gets (ArcSeparatedWorkspaceName()).
  std::u16string separated_workspace_name;
  // An earlier import already created that separated Workspace; importing
  // it separated again changes nothing.
  bool already_separated = false;
};

struct ArcImportPreview {
  ArcImportStatus status = ArcImportStatus::kNotFound;
  std::string snapshot_token;
  ArcImportStats stats;
  std::vector<std::u16string> target_workspace_names;
  std::vector<std::string> available_browser_profiles;
  size_t conflicting_workspace_count = 0;
  bool already_imported = false;
  bool history_available = false;
  bool arc_is_running = false;
  // The layout this preview (and its pending plan) was built for.
  bool folders_as_workspaces = false;
  std::vector<ArcImportPreviewArcProfile> arc_profiles;
};

// Explicit user choices carried from the mutation-free preview to Commit().
// Sidebar and history are independently selectable; native split recreation can
// be independently disabled, in which case split members remain in a named
// folder. Selected profiles determine which local Arc profile artifacts are
// included in the pre-commit safety backup.
struct ArcImportSelection {
  bool import_sidebar = true;
  bool import_history = false;
  bool reconstruct_splits = true;
  // Must equal the previewed layout; a mismatch is a stale preview.
  bool folders_as_workspaces = false;
  bool backup_confirmed = false;
  bool commit_confirmed = false;
  std::vector<std::string> selected_browser_profiles;
  // WS-ISO-10: Arc profiles (directory names of `arc_profiles`) whose spaces
  // become one fully separated Workspace each instead of importing here.
  // Empty keeps every space in this Profile.
  std::vector<std::string> separated_arc_profiles;
};

struct ArcImportCommitResult {
  ArcImportStatus status = ArcImportStatus::kTransactionFailed;
  ArcImportStats stats;
  size_t renamed_workspace_count = 0;
  size_t skipped_workspace_count = 0;
  size_t merged_workspace_count = 0;
  size_t reconstructed_split_count = 0;
  size_t approximated_four_pane_ratio_count = 0;
  // WS-ISO-10 outcome per separated Arc profile (ArcSeparatedImportOutcome).
  size_t separated_workspace_count = 0;
  size_t existing_separated_workspace_count = 0;
  size_t failed_separated_workspace_count = 0;
  ArcHistoryImportResult history;
};

using ArcImportPreviewCallback = base::OnceCallback<void(ArcImportPreview)>;
using ArcImportCommitCallback = base::OnceCallback<void(ArcImportCommitResult)>;

// The settings surface only needs the durable switch and the last observed
// result. The mirror itself runs in the background without a WebUI.
struct ArcSidebarMirrorState {
  bool enabled = false;
  bool folders_as_workspaces = false;
  // The first pass since enabling has not finished: `status` says nothing yet.
  bool checking = false;
  ArcImportStatus status = ArcImportStatus::kNoChanges;
  size_t managed_workspace_count = 0;
  size_t deferred_workspace_count = 0;
};

// Profile-scoped orchestration boundary for Arc import. Discovery, snapshot
// capture, parsing, and journal I/O run on MayBlock workers. Only Commit(),
// after an exact preview-token check and an explicit conflict policy, and the
// separately confirmed verified-backup recovery may mutate the authoritative
// tree. Both go through SessionBridge; neither edits native state in parallel.
class ArcImportService : public KeyedService {
 public:
  ArcImportService(Profile* profile, SessionBridge* session_bridge);
  ArcImportService(const ArcImportService&) = delete;
  ArcImportService& operator=(const ArcImportService&) = delete;
  ~ArcImportService() override;

  void Shutdown() override;

  void DiscoverAndPreview(ArcImportPlanOptions options,
                          ArcImportPreviewCallback callback);
  // Explicit user recovery only. Rolls back unchanged import-owned rows while
  // preserving independent baseline edits and temporary pages. Live/durable
  // tabs must reference no affected node or removed workspace. Refused
  // validation never replaces the tree; native tabs are never closed or moved.
  void RecoverFailedImport(ArcImportPreviewCallback callback);
  // Explicitly acknowledges an old, already failed import while retaining the
  // current tree and its immutable backup. This only clears the durable manual
  // recovery gate, so it cannot be mistaken for the rollback above.
  void DismissFailedImportKeepingCurrentTree(
      std::string expected_transaction_id,
      ArcImportPreviewCallback callback);
  void Commit(std::string snapshot_token,
              ArcConflictResolution conflict_resolution,
              ArcImportSelection selection,
              BrowserWindowInterface* browser,
              ArcImportCommitCallback callback);

  bool operation_in_progress() const { return operation_in_progress_; }

  // "Arc und Ahoi laufend synchronisieren": while enabled, every parsed Arc
  // sidebar snapshot is mirrored into the shared Workspaces and local sidebar
  // edits there are overwritten. The switch is persisted; the background pass
  // never creates a backup or journal and never touches history, cookies,
  // extensions or private Workspaces.
  ArcSidebarMirrorState GetSidebarMirrorState() const;
  ArcSidebarMirrorState SetSidebarMirrorEnabled(bool enabled);

 private:
  friend class ArcImportServiceTestPeer;
  struct DiscoveryResult;
  struct CommitContext;
  struct ManualRecoveryContext;

  static DiscoveryResult DiscoverImport(const base::FilePath& profile_path,
                                        ArcImportPlanOptions options);
  static DiscoveryResult DiscoverImportForMirror(
      const base::FilePath& profile_path,
      ArcImportPlanOptions options,
      bool allow_running_source,
      bool application_verified,
      std::optional<std::set<base::Uuid>> layout_candidates);
  static ArcImportPlanOptions ChooseMirrorLayout(
      const ArcImportSnapshot& snapshot,
      ArcImportPlanOptions fallback,
      const std::optional<std::set<base::Uuid>>& layout_candidates,
      ArcParseResult* parsed);
  bool HasAffectedLiveTabs(
      const ArcImportPreparedState& prepared,
      const std::vector<base::Uuid>& removed_workspaces = {}) const;
  void OnManualRecoveryJournalRead(ArcImportPreviewCallback callback,
                                   ArcImportJournalReadResult journal);
  void OnManualRecoveryBackupLoaded(
      std::unique_ptr<ManualRecoveryContext> context,
      ArcImportBackupRecoveryResult backup);
  void OnManualRecoveryFingerprints(
      std::unique_ptr<ManualRecoveryContext> context,
      std::optional<ArcImportManualRecoveryPlan> plan);
  void OnManualRecoveryNativeReadback(
      std::unique_ptr<ManualRecoveryContext> context,
      std::vector<std::unique_ptr<sessions::SessionWindow>> windows,
      SessionID active_window_id,
      bool read_error);
  void OnManualRecoveryFlushed(std::unique_ptr<ManualRecoveryContext> context,
                               bool success);
  void OnManualRecoveryJournalRestored(ArcImportPreviewCallback callback,
                                       bool success);
  void OnFailedImportDismissed(ArcImportPreviewCallback callback, bool success);
  void FinishManualRecoveryRejected(ArcImportPreviewCallback callback);

  void OnDiscoveryComplete(uint64_t generation,
                           ArcImportPreviewCallback callback,
                           DiscoveryResult result);
  void BeginPreparedRecovery(ArcImportPreviewCallback callback,
                             ArcImportPreparedState prepared);
  void OnRecoveryBackupLoaded(ArcImportPreviewCallback callback,
                              ArcImportPreparedState prepared,
                              tab_tree::TabTreeSnapshot recovery_start_tree,
                              ArcImportBackupRecoveryResult recovery);
  void OnRecoveryFingerprintsComputed(
      ArcImportPreviewCallback callback,
      ArcImportPreparedState prepared,
      tab_tree::TabTreeSnapshot recovery_start_tree,
      tab_tree::TabTreeSnapshot previous_tree,
      std::array<std::string, 2> fingerprints);
  void OnRecoveryPersistenceFlushed(ArcImportPreviewCallback callback,
                                    ArcImportPreparedState prepared,
                                    tab_tree::TabTreeSnapshot expected_tree,
                                    bool restore_previous_journal,
                                    bool persistence_flushed);
  void RestorePreparedRecoveryJournal(
      ArcImportPreviewCallback callback,
      std::optional<ArcImportCommittedState> previous_committed);
  void OnRecoveryJournalRestored(ArcImportPreviewCallback callback,
                                 bool journal_restored);
  void MarkPreparedRecoveryManual(ArcImportPreviewCallback callback,
                                  ArcImportPreparedState prepared);
  void FinishPreparedRecoveryManual(ArcImportPreviewCallback callback,
                                    bool journal_written);
  void OnCommitSourceValidated(std::string snapshot_token,
                               ArcConflictResolution conflict_resolution,
                               ArcImportSelection selection,
                               base::WeakPtr<BrowserWindowInterface> browser,
                               ArcImportCommitCallback callback,
                               ArcImportStatus validation_status);
  void OnPersistenceFlushedBeforeBackup(std::unique_ptr<CommitContext> context,
                                        bool persistence_flushed);
  void OnBackupComplete(std::unique_ptr<CommitContext> context,
                        ArcImportBackupResult backup);
  void OnBackupVerified(std::unique_ptr<CommitContext> context,
                        ArcImportBackupRecoveryResult recovery);
  void OnPreparedTreeFingerprintsComputed(
      std::unique_ptr<CommitContext> context,
      tab_tree::TabTreeSnapshot fingerprint_start_tree,
      std::array<std::string, 2> fingerprints);
  void OnPreparedJournalWritten(std::unique_ptr<CommitContext> context,
                                bool journal_written);
  void OnPreparedTreeFlushed(std::unique_ptr<CommitContext> context,
                             bool persistence_flushed);
  void OnRuntimePhaseWritten(std::unique_ptr<CommitContext> context,
                             bool journal_written);
  void BeginNativeSessionReceipt(std::unique_ptr<CommitContext> context);
  void OnNativeNavigationsReady(std::unique_ptr<CommitContext> context,
                                bool ready);
  void OnNativeSessionReadback(
      std::unique_ptr<CommitContext> context,
      std::vector<std::unique_ptr<sessions::SessionWindow>> windows,
      SessionID active_window_id,
      bool read_error);
  void OnRuntimePersistedJournalWritten(std::unique_ptr<CommitContext> context,
                                        bool journal_written);
  void OnCommittedPersistenceFlushed(std::unique_ptr<CommitContext> context,
                                     bool persistence_flushed);
  void FinishJournalWrite(std::unique_ptr<CommitContext> context,
                          bool journal_written);
  void OnPreparedAfterCommitFailure(std::unique_ptr<CommitContext> context,
                                    bool journal_written);
  void AbortPreparedAndFinish(std::unique_ptr<CommitContext> context,
                              ArcImportStatus failure_status);
  void RollbackAndFinish(std::unique_ptr<CommitContext> context,
                         ArcImportStatus failure_status);
  void MarkManualRecoveryAndFinish(std::unique_ptr<CommitContext> context);
  void FinishRecoveryRequired(std::unique_ptr<CommitContext> context,
                              bool journal_written);
  void FinishRollback(std::unique_ptr<CommitContext> context,
                      ArcImportStatus failure_status,
                      bool persistence_flushed);
  void FinishRollbackJournal(std::unique_ptr<CommitContext> context,
                             ArcImportStatus failure_status,
                             bool journal_restored);
  // WS-ISO-10: after the main Profile's transaction (or its verified no-op)
  // finished with `result`, creates the separated Workspaces and reports.
  void FinishWithSeparatedWorkspaces(std::unique_ptr<CommitContext> context);
  void OnSeparatedWorkspacesFinished(std::unique_ptr<CommitContext> context,
                                     ArcSeparatedImportOutcome outcome);

  bool CanImportHistory() const;
  ArcHistoryImportRunner* GetHistoryRunner();
  void HistoryFinishCommit(std::unique_ptr<CommitContext> context);
  void ImportNextHistoryProfile(std::unique_ptr<CommitContext> context);
  void OnHistoryTargetLoaded(std::unique_ptr<CommitContext> context,
                             std::string arc_profile,
                             base::FilePath target_path,
                             Profile* target);
  void OnHistoryProfileImported(std::unique_ptr<CommitContext> context,
                                ArcHistoryImportResult result);
  void RecoverHistoryBeforePreview(uint64_t generation,
                                   ArcImportPreviewCallback callback,
                                   DiscoveryResult result);
  void OnPreviewHistoryTargetLoaded(uint64_t generation,
                                    ArcImportPreviewCallback callback,
                                    DiscoveryResult result,
                                    base::FilePath target_path,
                                    Profile* target);
  void OnPreviewHistoryRecovered(uint64_t generation,
                                 ArcImportPreviewCallback callback,
                                 DiscoveryResult result,
                                 ArcHistoryImportResult history);
  void RunHistoryOperation(std::optional<ArcHistoryImportRequest> request,
                           ArcHistoryImportRunner::ImportCallback callback,
                           bool within_operation);
  void OnHistoryJournalRead(std::optional<ArcHistoryImportRequest> request,
                            ArcHistoryJournalReadResult journal);
  void OnHistoryPreparedRecovered(
      std::optional<ArcHistoryImportRequest> request,
      ArcImportStatus status);
  void StartHistoryImport(ArcHistoryImportRequest request);
  void OnHistoryBackupFlushed(ArcHistoryImportRequest request, bool success);
  void OnHistoryOperationFinished(ArcHistoryImportResult result);

  void StartSidebarMirror();
  void StopSidebarMirror();
  void OnSidebarMirrorTick();
  void BeginSidebarMirrorDiscovery(bool choose_layout);
  void OnSidebarMirrorSourceChecked(uint64_t generation, bool unchanged);
  void OnSidebarMirrorDiscovery(uint64_t generation,
                                bool choose_layout,
                                DiscoveryResult result);
  void ApplyCachedSidebarMirror();
  bool IsSidebarMirrorPrefRegistered() const;
  bool IsSidebarMirrorLayoutInitialized() const;
  std::vector<base::Uuid> ReadSidebarMirrorWorkspaceIds() const;
  void WriteSidebarMirrorWorkspaceIds(
      const std::vector<base::Uuid>& workspace_ids);

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<SessionBridge> session_bridge_ = nullptr;
  std::optional<ArcImportPlan> pending_plan_;
  std::optional<ArcSource> pending_source_;
  std::string pending_snapshot_token_;
  std::string pending_destination_fingerprint_;
  std::optional<ArcImportCommittedState> committed_journal_state_;
  uint64_t discovery_generation_ = 0;
  bool operation_in_progress_ = false;
  std::unique_ptr<ArcImportNavigationBarrier> navigation_barrier_;
  std::unique_ptr<ArcHistoryImportRunner> history_runner_;
  std::unique_ptr<ScopedProfileKeepAlive> history_keep_alive_;
  ArcHistoryImportRunner::ImportCallback history_callback_;
  bool history_owns_operation_ = false;

  base::RepeatingTimer sidebar_mirror_timer_;
  ArcSidebarMirrorState sidebar_mirror_state_;
  std::optional<ArcImportPlan> sidebar_mirror_plan_;
  std::optional<ArcSource> sidebar_mirror_source_;
  int64_t sidebar_mirror_source_size_ = -1;
  base::Time sidebar_mirror_source_modified_;
  std::string sidebar_mirror_snapshot_token_;
  uint64_t sidebar_mirror_generation_ = 0;
  bool sidebar_mirror_busy_ = false;
  // Validating Arc's signature hashes the whole bundle. Arc rewrites its
  // sidebar file constantly, so one mirror run validates once, not per change.
  bool sidebar_mirror_application_verified_ = false;
  bool sidebar_mirror_pass_finished_ = false;
  // Without this every tick would start the next discovery after a failed one,
  // with a signature check if it left no plan.
  base::TimeTicks sidebar_mirror_retry_at_;

  base::WeakPtrFactory<ArcImportService> weak_factory_{this};
};

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_H_
