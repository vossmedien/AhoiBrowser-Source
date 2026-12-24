// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_SESSION_BRIDGE_H_
#define AHOI_BROWSER_SESSION_SESSION_BRIDGE_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/tab_mru.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/cross_level_move.h"
#include "ahoi/browser/session/group_page_close.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/restore_attempt_guard.h"
#include "ahoi/browser/session/session_restore_integration.h"
#include "ahoi/browser/sync/profile_sync_ui_bridge.h"
#include "ahoi/browser/session/tab_tree_recovery.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_observer.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/sequence_checker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;
class TabStripModel;
namespace split_tabs {
class SplitTabVisualData;
}
namespace content {
class WebContents;
}
namespace extensions {
class Extension;
}

namespace ahoi {
namespace session {
enum class LinkedWorkspaceDeletion;
struct PendingWorkspaceConversion;
struct PortableWorkspaceStructure;
class WorkspaceStructureController;
split_tabs::SplitTabVisualData SplitVisuals(
    const sync::SharedSplitMetadata& split);
}  // namespace session

namespace extensions {
class NativeExtensionSetupOperation;
class TabGroupSidebarAdapter;
}

class CommandService;

namespace sync {
struct TabArchiveEntryRecord;
}

inline constexpr char kTabTreeDatabaseFilename[] = "Ahoi Tab Tree";

// Bridges persistent UUIDs to TabInterface, stable across drags and discards.
// Only TYPE_NORMAL windows of this exact regular Profile participate, never
// OTR. TabTreeStore owns the profile's SQLite database.
class SessionBridge : public KeyedService,
                      public BrowserCollectionObserver,
                      public TabStripModelObserver,
                      public WorkspaceServiceObserver,
                      public tab_tree::TabTreeObserver,
                      public session::WorkspaceSessionMetadataProvider,
                      public sync::ProfileSyncUiBridge {
 public:
  SessionBridge(Profile* profile,
                WorkspaceService* workspace_service,
                CommandService* command_service);
  SessionBridge(const SessionBridge&) = delete;
  SessionBridge& operator=(const SessionBridge&) = delete;
  ~SessionBridge() override;

  // KeyedService:
  void Shutdown() override;

  bool is_operational() const {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return !shutting_down_;
  }

  bool is_ready() const {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return tab_tree_ready_ && !shutting_down_;
  }

  session::TabTreeRecoveryNotice TakeRecoveryNotice();
  // Startup asks this before it reopens the last session unasked (K10).
  session::RestoreAttemptGuard& restore_attempt_guard() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return restore_attempt_guard_;
  }

  // Deterministic synchronization seams for the focused bridge tests. Product
  // UI never waits for disk: it renders the in-memory store immediately and
  // is refreshed when the background load completes.
  void RunWhenReadyForTesting(base::OnceClosure callback);
  void FlushPersistenceForTesting(base::OnceClosure callback);
  // Serializes the current authoritative tree through the persistence task
  // runner and reports whether the durable snapshot was written. Importers use
  // this before copying the SQLite database into a rollback backup.
  void FlushPersistenceForBackup(base::OnceCallback<void(bool)> callback);
  // Import commits own a stable saved-tree snapshot while real page
  // navigations acquire durable native session entries. Defers only automatic
  // title/URL mirroring for these IDs, never explicit user/store mutations.
  base::ScopedClosureRunner DeferSavedPageMetadataForNodes(
      std::vector<base::Uuid> node_ids);
  base::WeakPtr<sync::ProfileSyncUiBridge> GetWeakPtrForSync() override;
  base::CallbackListSubscription AddRuntimePresentationChangedCallback(
      base::RepeatingClosure callback);
  base::CallbackListSubscription AddTabTreeSnapshotChangedCallback(
      base::RepeatingCallback<void(const tab_tree::TabTreeSnapshot&)> callback)
      override;
  void RequestLocalTabCapture() override;
  sync::SharedTabNativeSupport GetSharedTabNativeSupport() const override;
  void RequestSharedTabCapture(uint64_t generation) override;
  sync::NativeExtensionSetupSnapshot ReadNativeExtensionSetup() override;
  void InitializeNativeExtensionSetup();
  void CommitWorkspaceStructureState(
      std::string state,
      base::RepeatingCallback<bool()> authorization,
      base::OnceCallback<void(bool)> completion,
      std::optional<tab_tree::TabTreeSnapshot> tree = std::nullopt);
  enum class PortableImportResult {
    kImported,
    kNoChanges,
    kConflict,
    kUnavailable,
    kFailed,
  };
  // Replans a previously inspected, detached portable file against the exact
  // durable state at the user's commit click. One SQLite transaction owns the
  // tree, archive/split metadata and rollback; no file path or Sync wire is
  // accepted at this boundary.
  void CommitPortableWorkspaceImport(
      const session::PortableWorkspaceStructure& imported,
      base::RepeatingCallback<bool()> authorization,
      base::OnceCallback<void(PortableImportResult)> completion);
  // Local domain operations persist offline without opening or focusing tabs.
  void ArchiveTemporaryPages(std::vector<base::Uuid> nodes,
                             base::OnceCallback<void(bool)> completion);
  bool CanArchiveTemporaryPages(const std::vector<base::Uuid>& nodes) const;
  std::vector<base::Uuid> GetArchivePageGroup(base::Uuid node_id) const;
  std::vector<sync::SharedSplitMetadata> GetStoredSplits() const;
  // Build the live split only after the user opened its members.
  bool MaterializeSplitForActivation(base::Uuid node_id);
  void RestoreArchivedPages(base::Uuid entry_id,
                            base::OnceCallback<void(bool)> completion);
  void RestoreArchivedPagesAt(base::Uuid entry_id,
                              tab_tree::ArchiveRestorePlacement placement,
                              base::OnceCallback<void(bool)> completion);
  std::vector<sync::TabArchiveEntryRecord> GetArchivedPages() const;
  // Pages of restored archive entries; they stay unloaded saved rows.
  std::set<base::Uuid> GetRestoredArchivePageIds() const;
  void DeleteArchivedPages(sync::TabArchiveEntryRecord expected,
                           base::OnceCallback<void(bool)> completion);
  [[nodiscard]] tab_tree::TabTreeStore::Result SetWorkspaceArchivePolicy(
      base::Uuid workspace_id,
      sync::SharedArchivePolicy policy);
  void OnNativeExtensionUserSettingsRequested(
      const ::extensions::Extension& extension,
      bool installed,
      bool enabled);
  void ApplyNativeExtensionSetup(
      sync::ExtensionRestoreRequest request,
      base::OnceCallback<void(sync::ExtensionRestoreResult)> completion)
      override;
  base::CallbackListSubscription AddSharedTabCaptureCallback(
      base::RepeatingCallback<void(uint64_t)> callback);

  // Read-only on the owning sequence. Includes every known live/cold split
  // in this Workspace and current native topology/ratios in all windows.
  // Unknown native splits, restore/apply/persist transitions are unavailable;
  // this never calls CaptureSplits, creates IDs, or writes structure state.
  [[nodiscard]] bool CaptureWorkspaceOrganization(
      const BrowserWindowInterface* browser,
      const base::Uuid& workspace_id,
      std::vector<tab_tree::TreeNode>* nodes,
      std::vector<sync::SharedSplitMetadata>* splits,
      uint64_t* generation);

  [[nodiscard]] bool ExportTabTreeSnapshot(
      tab_tree::TabTreeSnapshot* snapshot) override;
  [[nodiscard]] bool ExportTabTreeSyncSnapshot(
      tab_tree::TabTreeSnapshot* snapshot,
      std::string* baseline_receipt) override;
  void ApplySyncedTabTreeSnapshotWithReceipt(
      tab_tree::TabTreeSnapshot snapshot,
      std::string baseline_receipt,
      base::RepeatingCallback<bool()> authorization,
      base::OnceCallback<void(tab_tree::TabTreeStore::Result)> completion)
      override;
  // Applies a merged/repaired provider snapshot through the regular tree
  // authority, retaining local undo operations and notifying every runtime/UI
  // observer. It never writes a parallel sync-owned tree.
  [[nodiscard]] tab_tree::TabTreeStore::Result ApplySyncedTabTreeSnapshot(
      tab_tree::TabTreeSnapshot snapshot) override;

  // Narrow UI-thread execution seam for an already authenticated, single-tab
  // remote command. Callers still own policy/signature/replay validation.
  [[nodiscard]] bool OpenNormalTabFromRemoteCommand(
      const GURL& url,
      std::optional<base::Uuid> workspace_id) override;
  void ConfirmRemoteDownloadFromCommand(
      const GURL& url,
      base::RepeatingCallback<bool()> authorization,
      base::OnceCallback<void(bool)> completion) override;
  [[nodiscard]] bool FocusNormalTabFromRemoteCommand(
      std::string_view local_stable_key) override;
  [[nodiscard]] bool CloseNormalTabFromRemoteCommand(
      std::string_view local_stable_key) override;

  size_t tracked_window_count() const;
  size_t tracked_tab_count() const;

  tab_tree::TabTreeStore* tab_tree_store() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return tab_tree_store_.get();
  }

  // Window-local native groups; nullptr before readiness or after untracking.
  extensions::TabGroupSidebarAdapter* GetTabGroupSidebarAdapter(
      const BrowserWindowInterface* browser) const;

  std::optional<base::Uuid> GetWindowId(
      const BrowserWindowInterface* browser) const;
  BrowserWindowInterface* FindWindowById(const base::Uuid& window_id) const;

  bool SetActiveWorkspaceForWindow(BrowserWindowInterface* browser,
                                   const base::Uuid& workspace_id,
                                   WorkspaceActivationSource source);
  // Single writer (docs/ARCHITECTURE.md, handoff 011 S5): selects `tab`'s
  // Workspace in its window first and only then activates the tab, so an
  // Ahoi caller never leaves the active tab hidden in another Workspace for
  // the delayed sidebar reconciliation to repair. Returns false for an
  // untracked tab or when the Workspace switch is refused.
  [[nodiscard]] bool ActivateTabInItsWorkspace(tabs::TabInterface* tab,
                                               WorkspaceActivationSource source,
                                               bool user_gesture);
  std::optional<base::Uuid> ActivateRelativeWorkspaceForWindow(
      BrowserWindowInterface* browser,
      int delta,
      WorkspaceActivationSource source);
  std::optional<base::Uuid> GetActiveWorkspaceForWindow(
      const BrowserWindowInterface* browser) const;

  // SessionService integration. Snapshot getters return only validated Ahoi
  // state. Restore accepts stale workspace/node identities fail-safe: a
  // missing workspace falls back to the first persisted workspace, while a
  // missing or conflicting saved-page node leaves the tab temporary.
  std::optional<session::WindowSessionMetadata> GetWindowSessionMetadata(
      const BrowserWindowInterface* browser) const override;
  std::optional<session::TabSessionMetadata> GetTabSessionMetadata(
      const tabs::TabInterface* tab) const override;
  std::optional<session::WebsiteSessionBinding>
  GetWebsiteSessionBindingForWindow(
      const BrowserWindowInterface* browser) const override;
  std::optional<bool> IsTabInActiveWorkspace(
      const BrowserWindowInterface* browser,
      const tabs::TabInterface* tab) const override;
  [[nodiscard]] bool RestoreWindowSessionMetadata(
      BrowserWindowInterface* browser,
      const session::WindowSessionMetadata& metadata) override;
  [[nodiscard]] bool RestoreTabSessionMetadata(
      tabs::TabInterface* tab,
      const session::TabSessionMetadata& metadata) override;
  tabs::TabInterface* GetTabToActivateAfterClosing(
      const BrowserWindowInterface* browser,
      const tabs::TabInterface* closing) const override;
  bool AllowsBackToOpener(const tabs::TabInterface* tab) const override;
  // `own_website_sessions` selects the ADR 0011 level `website-sessions`
  // instead of `shared`; the level is fixed at creation.
  std::optional<base::Uuid> CreateWorkspace(
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      bool own_website_sessions = false,
      std::optional<themes::SpaceTheme> theme = std::nullopt);
  // Duplicates one active workspace, including its complete saved-page tree.
  // The duplicate receives a fresh identity and is placed directly after the
  // source in workspace order. It keeps the source's level; an own
  // website-session level starts with a fresh, empty session. No ID is returned unless the store mutation
  // and the in-memory workspace snapshot both succeed.
  std::optional<base::Uuid> DuplicateWorkspace(
      const base::Uuid& source_workspace_id,
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      std::optional<themes::SpaceTheme> theme = std::nullopt);
  [[nodiscard]] tab_tree::TabTreeStore::Result UpdateWorkspacePresentation(
      const base::Uuid& workspace_id,
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb);
  [[nodiscard]] tab_tree::TabTreeStore::Result UpdateWorkspacePresentation(
      const base::Uuid& workspace_id,
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      std::optional<themes::SpaceTheme> theme);
  // Synchronous deletion for Workspaces without open pages in their own
  // website-session partition. Returns kCancelled when such pages are open;
  // use DeleteWorkspaceClosingIsolatedPages() then.
  [[nodiscard]] tab_tree::TabTreeStore::Result DeleteWorkspace(
      const base::Uuid& workspace_id);
  using WorkspaceDeletionCallback =
      base::OnceCallback<void(tab_tree::TabTreeStore::Result)>;
  // Deletes a Workspace. Open pages in its own website-session partition are
  // asked as one group with before-unload; a veto reports kCancelled and
  // leaves the tree, tabs, binding and data unchanged. After the tree commit
  // those pages close, the binding is retired and the partition's data and
  // directory are removed, resumable after a crash (ADR 0011, handoff 003).
  // Pages in the default partition move to the fallback Workspace as before.
  void DeleteWorkspaceClosingIsolatedPages(const base::Uuid& workspace_id,
                                           WorkspaceDeletionCallback done);
  // True when the Workspace uses its own website-session partition.
  bool HasOwnWebsiteSessions(const base::Uuid& workspace_id) const;
  // ADR 0012 (handoff 080): merges `source_id` into `target_id` in one tree
  // transaction. When both share one web context, open pages move along and
  // the merge can be undone. Otherwise the source's pages are asked first (a
  // veto changes nothing), its website sessions are retired as on deletion and
  // there is no undo. Link routing follows to the target.
  void MergeWorkspace(const base::Uuid& source_id,
                      const base::Uuid& target_id,
                      bool into_folder,
                      WorkspaceDeletionCallback done);
  // True when neither Workspace has its own website sessions.
  bool SharesWebContext(const base::Uuid& source_id,
                        const base::Uuid& target_id) const;

  enum class WorkspaceConversionResult {
    kConverted,
    kCancelled,
    kUnavailable,
    kFailed,
  };
  // ADR 0011 step 2 (handoff 052): moves a Workspace of this (main) Profile
  // into a new fully separated Workspace with the same id and position. Its
  // open pages are asked first; a veto (kCancelled) changes nothing. Logins and
  // site data stay. The source Workspace is deleted only after the import.
  void ConvertWorkspaceToIsolated(
      const base::Uuid& workspace_id,
      base::OnceCallback<void(WorkspaceConversionResult)> done);
  // ADR 0015 (#30, session_bridge_workspace_link.cc): "Mit Profil
  // verknüpfen" moves `workspace_id` like a conversion into the existing
  // separated Profile `target_profile_dir`, presented in place of `source`;
  // an empty target ("Verknüpfung lösen") moves a Workspace of this separated
  // Profile into a new one. A separated source left without Workspace is
  // deleted afterwards only if the dialog's `confirmed` plan said so (K3).
  void LinkWorkspaceToProfile(
      const base::Uuid& workspace_id,
      std::string target_profile_dir,
      session::LinkedWorkspaceDeletion confirmed,
      BrowserWindowInterface* source,
      base::OnceCallback<void(WorkspaceConversionResult)> done);
  // Receiving side of a link: imports `pending.structure` into this Profile.
  void ImportLinkedWorkspace(session::PendingWorkspaceConversion pending,
                             int attempt);

  // ADR 0011 WS-ISO-05 (session_bridge_cross_level_move.cc): moving an
  // item to a Workspace of another Profile. Source side: check and detach
  // the item under `root_ids` (saved roots and/or open temporary pages).
  session::CrossLevelMoveCheck CheckCrossLevelMove(
      const std::vector<base::Uuid>& root_ids,
      session::CrossLevelMovePayload* payload);
  // Asks the item's open pages as one before-unload group. `done` gets the
  // saved pages that were open and the URLs of open temporary pages, or
  // nullopt after a veto; the pages stay open until the commit.
  struct CrossLevelOpenPages {
    // Every open page of the item; reopened in the target.
    std::vector<base::Uuid> open_ids;
    // For an undo: open saved pages and the URLs of open temporary pages.
    std::vector<base::Uuid> saved_ids;
    std::vector<GURL> temporary_urls;
  };
  void AskCrossLevelMovePages(
      const std::vector<base::Uuid>& root_ids,
      base::OnceCallback<void(std::optional<CrossLevelOpenPages>)> done);
  // After the target imported the item: deletes its saved roots in one undo
  // entry (returned as the receipt's subject) and closes the agreed pages.
  // With `commit` false the pages simply stay.
  std::optional<base::Uuid> FinishCrossLevelMoveSource(
      const std::vector<base::Uuid>& root_ids,
      bool commit);
  // Target side: imports the item under `workspace_id` with fresh ids.
  void ImportCrossLevelMove(
      session::CrossLevelMovePayload payload,
      base::Uuid workspace_id,
      base::OnceCallback<void(std::optional<session::CrossLevelMovePlacement>)>
          done,
      int attempt = 0);
  // Opens saved pages by URL in `window` and binds them, then rebuilds
  // their split. Pages that are already open are left as they are.
  // With `activate_first` the first page is shown, in its Workspace.
  void ReopenCrossLevelPages(BrowserWindowInterface* window,
                             const std::vector<base::Uuid>& node_ids,
                             bool activate_first);
  // Undo, target side: asks the copy's open pages, then removes the copy
  // without an undo entry. `done(false)` after a veto.
  void RemoveCrossLevelCopy(const std::vector<base::Uuid>& root_ids,
                            base::OnceCallback<void(bool)> done);
  std::optional<session::LatestTreeUndo> GetLatestTreeUndo();

  // Binds one validated, active saved-page row to a currently tracked native
  // tab. A persistent node cannot be bound to two runtime tabs. Rebinding one
  // tab to another node is atomic from callers' perspective.
  [[nodiscard]] bool BindTreeNodeToTab(const tab_tree::TreeNode& node,
                                       tabs::TabInterface* tab);
  // Promotes a live temporary tab into a persistent saved-page row at the end
  // of the active workspace root. Repeated calls are idempotent and return the
  // existing durable node id. The bridge is never constructed for OTR
  // profiles, so this path cannot persist incognito state. The chooser of a
  // new split is no page and is not saved.
  std::optional<base::Uuid> SaveTabAtWorkspaceRoot(
      BrowserWindowInterface* browser,
      tabs::TabInterface* tab);
  // Whether `tab` still shows the chooser ("Select a tab") of a new split.
  static bool IsSplitTabChooser(tabs::TabInterface* tab);
  void UnbindTreeNodeFromTab(tabs::TabInterface* tab);
  // Converts a saved runtime tab back to a temporary tab while retaining its
  // workspace assignment, so it appears below the saved-tree separator.
  [[nodiscard]] tab_tree::TabTreeStore::Result MakeTabTemporary(
      tabs::TabInterface* tab);
  void RequestTemporaryTabOrderSync(tabs::TabInterface* tab, std::optional<base::Uuid> target_node_id = std::nullopt, bool before_target = true);

  tabs::TabInterface* FindTabByTreeNodeId(const base::Uuid& node_id) const;
  // Crest 146 #7: closes the tab bound to `node_id` at most once while that
  // tab is alive, so a repeated delete during a pending beforeunload does not
  // close again. False when no tab is bound.
  bool CloseTabForNodeOnce(const base::Uuid& node_id);
  // Resolves the stable id published for a command-bar open-tab item: the
  // tab's shared tree UUID (saved and temporary pages); a process-local
  // TabHandle id prefixed with "runtime:" is still accepted.
  tabs::TabInterface* FindTabForOpenTabStableId(
      std::string_view stable_id) const;
  std::optional<base::Uuid> FindTreeNodeIdForTab(
      const tabs::TabInterface* tab) const;
  // Full shared identity, including temporary pages. The older getter above
  // intentionally retains its saved-row/payload meaning for native UI callers.
  std::optional<base::Uuid> FindSharedTreeNodeIdForTab(
      const tabs::TabInterface* tab) const;
  std::optional<base::Uuid> GetPresenceIdForTab(const tabs::TabInterface* tab) const;
  bool IsSharedBindingInvalidatedForTab(const tabs::TabInterface* tab) const;
  void RejoinTemporaryTabOnUserActivation(tabs::TabInterface* tab);
  std::string GetPresenceStableKeyForTab(const tabs::TabInterface* tab) const;
  std::optional<base::Uuid> GetWorkspaceForTab(
      const tabs::TabInterface* tab) const;
  // Includes temporary and in-flight detached tabs, not just saved-page
  // bindings. Recovery must not silently remove their workspace assignment.
  bool HasLiveTabsInWorkspace(const base::Uuid& workspace_id) const;
  // Returns the runtime tab restored or most recently selected for one
  // workspace in `browser`. The weak entry is owned by the bridge and is
  // discarded as soon as the tab leaves the tracked window/workspace.
  tabs::TabInterface* GetLastActiveTabForWorkspace(
      const BrowserWindowInterface* browser,
      const base::Uuid& workspace_id) const;
  // The last-used-tab command: activates the tab selected before the current
  // one in `browser`'s active Workspace. Tabs of other Workspaces or windows
  // are never chosen. Returns false when there is none.
  bool ActivateLastUsedTab(BrowserWindowInterface* browser);
  tabs::TabInterface* FindTabByWebContents(
      const content::WebContents* contents) const;
  TabStripModel* FindTabStripModelForTab(const tabs::TabInterface* tab) const;
  content::WebContents* FindWebContentsForTab(
      const tabs::TabInterface* tab) const;

 private:
  friend class SessionBridgeCommandPublishTest;
  enum class TabTreeLoadStatus { kMissing, kLoaded, kFailed };

  struct TabTreeLoadResult {
    TabTreeLoadStatus status = TabTreeLoadStatus::kFailed;
    session::TabTreeRecoveryNotice notice;
    tab_tree::TabTreeStore::PersistenceSnapshot snapshot;
  };

  struct WindowState {
    base::Uuid window_id;
    raw_ptr<TabStripModel> tab_strip_model = nullptr;
    std::map<base::Uuid, base::WeakPtr<tabs::TabInterface>> last_active_tabs;
    // Real tab activations in this window, most recent first.
    TabMru mru;
  };

  struct RuntimeTabState {
    raw_ptr<TabStripModel> tab_strip_model = nullptr;
    base::WeakPtr<tabs::TabInterface> tab;
    base::WeakPtr<content::WebContents> web_contents;
    std::optional<base::Uuid> node_id;
    std::optional<base::Uuid> workspace_id;
    base::Uuid presence_id;
    size_t presence_generation = 0;
    // Reserved before the deferred SQLite insert; Chromium's session metadata
    // can already retain this identity without doing disk work on insertion.
    base::Uuid pending_node_id;
    bool is_temporary = true;
    // A peer's removal must not recreate the shared page merely on a favicon
    // callback. A subsequent explicit navigation/save may create a new page.
    bool shared_binding_invalidated = false;
    // Handoff 010 R6: a page of a deleted Workspace's own sessions waits for
    // its close. It is never bound, re-homed or given a temporary node.
    bool closing_with_deleted_workspace = false;
    std::u16string last_observed_title;
    base::TimeTicks last_title_write;  // Limits pages with a ticking title.
    bool title_write_pending = false;
    GURL last_observed_url;
    base::Time last_activated_at;
    base::CallbackListSubscription tab_ui_change_subscription;
    base::CallbackListSubscription will_discard_contents_subscription;
    base::CallbackListSubscription will_detach_subscription;
    base::CallbackListSubscription did_insert_subscription;
  };

  bool ShouldTrackBrowser(const BrowserWindowInterface* browser) const;
  void TrackBrowser(BrowserWindowInterface* browser);
  void UntrackBrowser(BrowserWindowInterface* browser,
                      bool tab_strip_model_destroyed);
  void TrackRuntimeTab(TabStripModel* model,
                       tabs::TabInterface* tab,
                       content::WebContents* contents);
  void RemoveRuntimeTab(tabs::TabInterface* tab);
  void UpdateRuntimeTabContents(tabs::TabInterface* tab,
                                content::WebContents* old_contents,
                                content::WebContents* new_contents);
  [[nodiscard]] bool InitializeTabTree();
  void BeginTabTreeLoad();
  void OnTabTreeLoaded(TabTreeLoadResult result);
  [[nodiscard]] bool FinishRuntimeInitialization();
  // Website-session removal for deleted Workspaces (handoff 003).
  std::vector<tabs::TabInterface*> IsolatedPagesOfWorkspace(
      const base::Uuid& workspace_id,
      const std::optional<session::WebsiteSessionBinding>& binding) const;
  tab_tree::TabTreeStore::Result CommitWorkspaceDeletion(
      const base::Uuid& workspace_id,
      const std::optional<session::WebsiteSessionBinding>& isolated_binding);
  void OnWorkspaceDeletionPagesAnswered(
      base::Uuid workspace_id,
      std::vector<base::WeakPtr<content::WebContents>> asked_pages,
      WorkspaceDeletionCallback done,
      bool all_agreed);
  // Handoff 080.
  void OnWorkspaceMergePagesAnswered(
      base::Uuid source_id,
      base::Uuid target_id,
      bool into_folder,
      std::vector<base::WeakPtr<content::WebContents>> asked_pages,
      WorkspaceDeletionCallback done,
      bool all_agreed);
  tab_tree::TabTreeStore::Result CommitWorkspaceMerge(
      const base::Uuid& source_id,
      const base::Uuid& target_id,
      bool into_folder,
      const std::vector<tabs::TabInterface*>& closing);
  void RefreshWorkspacesAfterUndo();
  // Crest 142 R3: the windows and unbound tabs an undoable merge moved from
  // its source to the target. In memory only; neither survives a restart.
  struct MergeRuntimeReceipt {
    base::Uuid target_id;
    std::vector<base::Uuid> window_ids;
    std::vector<base::WeakPtr<tabs::TabInterface>> unbound_tabs;
  };
  void RestoreMergeRuntimeForRevived(const std::set<base::Uuid>& live);
  // Handoff 052, source side.
  void HandOverWorkspace(
      const base::Uuid& workspace_id,
      std::string target_dir,
      session::LinkedWorkspaceDeletion confirmed,
      base::OnceCallback<void(WorkspaceConversionResult)> done);
  void OnConversionPagesAnswered(
      base::Uuid workspace_id,
      std::string target_dir,
      session::LinkedWorkspaceDeletion confirmed,
      std::vector<GURL> reopen_urls,
      base::OnceCallback<void(WorkspaceConversionResult)> done,
      bool all_agreed);
  void OnWorkspaceConverted(
      base::Uuid workspace_id,
      session::LinkedWorkspaceDeletion confirmed,
      base::OnceCallback<void(WorkspaceConversionResult)> done,
      bool imported);
  // Handoff 052, receiving side (a Profile registered as `converting`).
  void ContinueWorkspaceConversion(const std::string& profile_dir);
  void ImportConvertedWorkspace(session::PendingWorkspaceConversion pending,
                                int attempt);
  void OnConvertedWorkspaceImported(session::PendingWorkspaceConversion pending,
                                    int attempt,
                                    PortableImportResult result);
  void ClearRetiredWebsiteSessionData(base::Uuid context_id);
  // Crest 146 #2/#3: clears the retired partition once every page that closes
  // with this deletion or merge is gone, bounded by `deadline` for a hung
  // renderer, instead of after a fixed delay.
  void ClearRetiredWebsiteSessionDataAfterCloses(
      base::Uuid context_id,
      std::vector<base::WeakPtr<content::WebContents>> closing,
      base::TimeTicks deadline);
  std::vector<base::WeakPtr<content::WebContents>>
  WebContentsClosingWithDeletedWorkspace() const;
  void ResumeWebsiteSessionRemovals();
  void OnWebsiteSessionDirectoryDeleted(base::Uuid context_id, bool deleted);
  void ScheduleTabTreePersistence();
  void PersistTabTreeNow();
  void NotifyTabTreeSnapshotChanged();
  void OnLocalTabTreePersisted(
      tab_tree::TabTreeStore::PersistenceSnapshot snapshot,
      bool success);
  void OnSyncedTabTreePersisted(
      tab_tree::TabTreeStore::PersistenceSnapshot before,
      tab_tree::TabTreeStore::PersistenceSnapshot projected,
      std::shared_ptr<std::atomic<bool>> cancelled,
      base::RepeatingCallback<bool()> authorization,
      tab_tree::TabTreeStore::Result result);
  void CancelPendingSyncedTabTreeApply();
  bool PublishSyncedTabTreeSnapshot();
  static TabTreeLoadResult LoadTabTreeSnapshot(const base::FilePath& path);
  static bool PersistTabTreeSnapshot(const base::FilePath& path, tab_tree::TabTreeStore::PersistenceSnapshot snapshot);
  void EnsureTreeNodeForTab(tabs::TabInterface* tab);
  void CreateTemporaryNodeForTab(tabs::TabInterface* tab);
  void DeleteClosedTemporaryPage(const base::Uuid& node_id);
  void ScheduleTemporaryPageClose(tabs::TabInterface* tab);
  void ScheduleTemporaryTabOrderSync(TabStripModel* tab_strip_model, tabs::TabInterface* moved_tab, std::optional<base::Uuid> target_node_id = std::nullopt, bool before_target = true);
  void SyncTemporaryTabOrder(base::Uuid window_id, base::Uuid workspace_id, base::Uuid source_node_id, std::optional<base::Uuid> target_node_id, bool before_target, uint64_t generation);
  void HandleTombstonedTabBinding(tabs::TabInterface* tab, base::Uuid node_id, bool invalidate_binding);
  bool CanAutoCloseRemotelyTombstonedTab(tabs::TabInterface* tab) const;
  void ScheduleCloseRemotelyTombstonedTemporaryTabs(
      std::vector<base::WeakPtr<tabs::TabInterface>> tabs);
  void CloseRemotelyTombstonedTemporaryTabs(
      std::vector<base::WeakPtr<tabs::TabInterface>> tabs);
  void OnRemoteTombstoneBeforeUnloadAnswered(uint64_t close_id,
      base::WeakPtr<tabs::TabInterface> tab,
      bool all_agreed);
  void ScheduleTreeNodeBinding(tabs::TabInterface* tab);
  void UnbindTreeNodeFromTabInternal(tabs::TabInterface* tab,
                                     bool clear_workspace);
  void PublishCommandItems();
  void PublishOpenTabCommandItems();
  void ScheduleCommandItemsPublish();
  void FlushPendingCommandItems();

  // Workspace session continuity lives in a separate implementation unit so
  // Chromium session seams do not leak into the persistent tree/runtime code.
  std::vector<base::Uuid> OrderedWorkspaceIdsForSession() const;
  // Persists the level of a Workspace about to be created. Bound before the
  // tree commit: a crash in between leaves an orphan binding that startup
  // retires, never a Workspace that silently falls back to `shared`.
  bool BindNewWorkspaceLevel(const base::Uuid& workspace_id,
                             bool own_website_sessions);
  // This Profile's entry when it carries a fully separated Workspace.
  std::optional<session::IsolatedProfileEntry> FindIsolatedProfileEntry() const;
  void ApplyPendingSessionMetadata();
  [[nodiscard]] bool ApplyWindowSessionMetadataNow(
      BrowserWindowInterface* browser,
      const session::WindowSessionMetadata& metadata);
  [[nodiscard]] bool ApplyTabSessionMetadataNow(
      tabs::TabInterface* tab,
      const session::TabSessionMetadata& metadata);
  void PersistWindowSessionMetadata(BrowserWindowInterface* browser);
  void PersistTabSessionMetadata(tabs::TabInterface* tab);
  void UpdateLastActiveTab(TabStripModel* model, tabs::TabInterface* tab);
  void RestoreLastActiveTabFlag(tabs::TabInterface* tab, bool last_active);
  void RemoveTabFromLastActiveState(tabs::TabInterface* tab);

  void OnTabWillDiscardContents(tabs::TabInterface* tab,
                                content::WebContents* old_contents,
                                content::WebContents* new_contents);
  void OnTabWillDetach(tabs::TabInterface* tab,
                       tabs::TabInterface::DetachReason reason);
  void OnTabDidInsert(tabs::TabInterface* tab);
  void OnTabUIChanged(tabs::TabInterface* tab);
  void ResumeSavedPageMetadataForNodes(std::vector<base::Uuid> node_ids);
  void RemoveDetachedTabIfStillUnattached(
      uintptr_t tab_key, base::WeakPtr<tabs::TabInterface> tab_weak_ptr);

  bool WorkspaceExists(const base::Uuid& workspace_id) const;
  bool RefreshWorkspaceSnapshot();
  void ScheduleWorkspaceReconciliation();
  void ReconcileWorkspaces();
  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip_model) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;

  // WorkspaceServiceObserver:
  void OnWorkspaceListChanged() override;
  void OnActiveWorkspaceChanged(
      const base::Uuid& window_id,
      const std::optional<base::Uuid>& old_workspace_id,
      const std::optional<base::Uuid>& new_workspace_id,
      WorkspaceActivationSource source) override;

  // tab_tree::TabTreeObserver:
  void OnTabTreeChanged(const tab_tree::TabTreeChange& change) override;

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<WorkspaceService> workspace_service_ = nullptr;
  raw_ptr<CommandService> command_service_ = nullptr;
  std::unique_ptr<tab_tree::TabTreeStore> tab_tree_store_;
  // Last successful disk commit. Sync may export only matching CURRENT RAM.
  std::optional<tab_tree::TabTreeStore::PersistenceSnapshot> durable_tree_snapshot_;
  base::FilePath tab_tree_database_path_;
  scoped_refptr<base::SequencedTaskRunner> persistence_task_runner_;
  base::OneShotTimer persistence_timer_;
  base::OneShotTimer command_publish_timer_;
  session::TabTreeRecoveryNotice recovery_notice_;
  base::OnceClosure ready_callback_for_testing_;
  base::ScopedObservation<ProfileBrowserCollection, BrowserCollectionObserver> browser_collection_observation_{this};
  base::RepeatingClosureList runtime_presentation_changed_callbacks_;
  base::RepeatingCallbackList<void(uint64_t)> shared_tab_capture_callbacks_;
  base::RepeatingCallbackList<void(const tab_tree::TabTreeSnapshot&)> tab_tree_snapshot_changed_callbacks_;
  std::shared_ptr<std::atomic<bool>> pending_tree_apply_cancelled_;
  base::OnceCallback<void(tab_tree::TabTreeStore::Result)> pending_tree_apply_completion_;
  // Suppress only the synchronous remote publication, never disk/local edits.
  bool applying_synced_tree_snapshot_ = false;
  std::optional<std::vector<std::pair<base::Uuid, base::WeakPtr<tabs::TabInterface>>>> synced_tombstoned_temporary_tabs_;
  uint64_t next_remote_tombstone_close_id_ = 0;
  std::map<uint64_t, std::unique_ptr<session::GroupPageClose>> remote_tombstone_closes_;
  std::map<BrowserWindowInterface*, WindowState> windows_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<base::Uuid, raw_ptr<BrowserWindowInterface>> id_windows_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<const TabStripModel*, std::unique_ptr<extensions::TabGroupSidebarAdapter>> tab_group_sidebar_adapters_;
  std::map<TabStripModel*, raw_ptr<BrowserWindowInterface>> model_windows_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<std::pair<base::Uuid, base::Uuid>, uint64_t> pending_temporary_tab_order_sync_ GUARDED_BY_CONTEXT(sequence_checker_);
  uint64_t next_temporary_tab_order_sync_generation_ = 0;
  std::map<tabs::TabInterface*, RuntimeTabState> runtime_tabs_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<base::Uuid, base::WeakPtr<tabs::TabInterface>> closing_node_tabs_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<base::Uuid, MergeRuntimeReceipt> merge_runtime_receipts_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<base::Uuid, base::WeakPtr<tabs::TabInterface>> node_tabs_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<base::Uuid, size_t> deferred_metadata_nodes_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::set<base::Uuid> pending_temporary_closes_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::map<content::WebContents*, base::WeakPtr<tabs::TabInterface>> contents_tabs_ GUARDED_BY_CONTEXT(sequence_checker_);
  struct PendingWindowSessionMetadata {
    base::WeakPtr<BrowserWindowInterface> browser;
    session::WindowSessionMetadata metadata;
  };
  struct PendingTabSessionMetadata {
    base::WeakPtr<tabs::TabInterface> tab;
    session::TabSessionMetadata metadata;
  };
  std::vector<PendingWindowSessionMetadata> pending_window_session_metadata_ GUARDED_BY_CONTEXT(sequence_checker_);
  std::vector<PendingTabSessionMetadata> pending_tab_session_metadata_ GUARDED_BY_CONTEXT(sequence_checker_);
  bool workspace_reconciliation_scheduled_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  bool tab_tree_ready_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  bool persistence_enabled_ GUARDED_BY_CONTEXT(sequence_checker_) = true;
  bool session_metadata_provider_registered_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  bool shutting_down_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  SEQUENCE_CHECKER(sequence_checker_);
  std::map<std::string, std::unique_ptr<extensions::NativeExtensionSetupOperation>> extension_setup_operations_;
  base::CallbackListSubscription extension_user_settings_subscription_;
  std::unique_ptr<session::WorkspaceStructureController> workspace_structure_controller_;
  std::unique_ptr<session::GroupPageClose> workspace_deletion_close_;
  // Agreed pages of a Workspace being converted (handoff 052); closed after import.
  std::unique_ptr<session::GroupPageClose> workspace_conversion_close_;
  bool workspace_conversion_running_ = false;
  // ADR 0015: the window a linked Workspace is presented in afterwards.
  base::WeakPtr<BrowserWindowInterface> workspace_link_source_;
  // WS-ISO-05: agreed pages of a cross-level move and of its undo copy removal.
  std::unique_ptr<session::GroupPageClose> cross_level_close_;
  std::unique_ptr<session::GroupPageClose> cross_level_copy_close_;
  session::RestoreAttemptGuard restore_attempt_guard_;
  base::CallbackListSubscription session_restored_subscription_;
  base::WeakPtrFactory<SessionBridge> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_SESSION_SESSION_BRIDGE_H_
