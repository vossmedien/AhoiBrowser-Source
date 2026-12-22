// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/workspace_structure_controller.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/extensions/native_extension_setup_operation.h"
#include "ahoi/browser/extensions/tab_group_sidebar_adapter.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/session_prefs.h"
#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi {

SessionBridge::SessionBridge(Profile* profile,
                             WorkspaceService* workspace_service,
                             CommandService* command_service)
    : profile_(profile),
      workspace_service_(workspace_service),
      command_service_(command_service),
      // An off-the-record Profile writes through to its parent's preferences;
      // its shutdown must not remove the mark of a running attempt.
      restore_attempt_guard_(profile && !profile->IsOffTheRecord()
                                 ? profile->GetPrefs()
                                 : nullptr) {
  if (profile_ && !profile_->IsOffTheRecord()) {
    session_restored_subscription_ =
        SessionRestore::RegisterOnSessionRestoredCallback(base::BindRepeating(
            [](SessionBridge* bridge, Profile* profile, int) {
              if (bridge->profile_ == profile) {
                bridge->restore_attempt_guard_.OnRestoreFinished();
              }
            },
            base::Unretained(this)));
  }
  if (!profile_ || !workspace_service_ || !command_service_ ||
      profile_->IsOffTheRecord() || !profile_->IsRegularProfile() ||
      !profile_->AllowsBrowserWindows()) {
    shutting_down_ = true;
    return;
  }

  if (!InitializeTabTree()) {
    shutting_down_ = true;
    return;
  }
  if (!session::RegisterWorkspaceSessionMetadataProvider(profile_, this)) {
    shutting_down_ = true;
    tab_tree_store_.reset();
    return;
  }
  session_metadata_provider_registered_ = true;
  InitializeNativeExtensionSetup();
  BeginTabTreeLoad();
}

SessionBridge::~SessionBridge() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Shutdown();
}

base::WeakPtr<sync::ProfileSyncUiBridge> SessionBridge::GetWeakPtrForSync() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return weak_ptr_factory_.GetWeakPtr();
}

extensions::TabGroupSidebarAdapter* SessionBridge::GetTabGroupSidebarAdapter(
    const BrowserWindowInterface* browser) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!ShouldTrackBrowser(browser)) {
    return nullptr;
  }
  const auto it = tab_group_sidebar_adapters_.find(browser->GetTabStripModel());
  return it == tab_group_sidebar_adapters_.end() ? nullptr : it->second.get();
}

void SessionBridge::Shutdown() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  session_restored_subscription_ = {};
  restore_attempt_guard_.OnOrderlyShutdown();
  tab_group_sidebar_adapters_.clear();
  workspace_structure_controller_.reset();
  if (session_metadata_provider_registered_) {
    session::UnregisterWorkspaceSessionMetadataProvider(profile_, this);
    session_metadata_provider_registered_ = false;
  }
  if (shutting_down_) {
    return;
  }

  CancelPendingSyncedTabTreeApply();
  persistence_timer_.Stop();
  if (command_service_) { command_service_->SetPendingRefreshCallback({}); }
  while (!pending_temporary_closes_.empty()) {
    const auto node_id = *pending_temporary_closes_.begin();
    DeleteClosedTemporaryPage(node_id);
  }
  if (tab_tree_ready_ && persistence_enabled_ && tab_tree_store_) {
    PersistTabTreeNow();
  }
  shutting_down_ = true;
  command_publish_timer_.Stop();
  remote_tombstone_closes_.clear();
  extension_setup_operations_.clear();
  extension_user_settings_subscription_ = {};
  tab_tree_ready_ = false;
  workspace_reconciliation_scheduled_ = false;
  weak_ptr_factory_.InvalidateWeakPtrs();

  browser_collection_observation_.Reset();
  if (workspace_service_) {
    workspace_service_->RemoveObserver(this);
  }
  TabStripModelObserver::StopObservingAll(this);
  if (tab_tree_store_) {
    tab_tree_store_->RemoveObserver(this);
  }

  if (workspace_service_) {
    for (const auto& [browser, window] : windows_) {
      workspace_service_->ForgetWindow(window.window_id);
    }
  }
  contents_tabs_.clear();
  node_tabs_.clear();
  runtime_tabs_.clear();
  pending_tab_session_metadata_.clear();
  pending_window_session_metadata_.clear();
  model_windows_.clear();
  id_windows_.clear();
  windows_.clear();
  profile_ = nullptr;
  workspace_service_ = nullptr;
  command_service_ = nullptr;
  tab_tree_store_.reset();
  if (ready_callback_for_testing_) {
    std::move(ready_callback_for_testing_).Run();
  }
  if (pending_tree_apply_completion_) {
    std::move(pending_tree_apply_completion_)
        .Run(tab_tree::TabTreeStore::Result::kCancelled);
  }
}

bool SessionBridge::InitializeTabTree() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto store = std::make_unique<tab_tree::TabTreeStore>();
  if (!store->InitializeInMemory()) {
    return false;
  }

  // Canonical empty-profile Inbox, shared with Mobile. Loading an existing
  // native store replaces this bootstrap unchanged; never rename/move old data.
  const base::Time now = base::Time::UnixEpoch();
  tab_tree::Workspace workspace;
  workspace.id =
      base::Uuid::ParseLowercase("83699047-edf8-580d-948d-9c37acc35cb6");
  workspace.name = u"Inbox";
  workspace.sort_key = "0";
  workspace.created_at = now;
  workspace.modified_at = now;
  // ADR 0011: a fully separated Workspace's Profile starts with that
  // Workspace, registered before the Profile existed, never with the shared
  // Inbox identity. ADR 0015: its founding member, which for a Profile made
  // by "Verknüpfung lösen" is not the Profile id.
  if (const std::optional<session::IsolatedProfileEntry> isolated =
          FindIsolatedProfileEntry()) {
    const session::LinkedWorkspace founding =
        session::FoundingWorkspace(*isolated);
    workspace.id = founding.workspace_id;
    workspace.name = founding.name;
    workspace.icon = founding.icon;
    workspace.accent_argb = founding.accent_argb;
  }
  if (store->CreateWorkspace(workspace) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return false;
  }
  if (!workspace_service_->ReplaceWorkspaces({workspace})) {
    return false;
  }

  tab_tree_store_ = std::move(store);
  tab_tree_database_path_ =
      profile_->GetPath().AppendASCII(kTabTreeDatabaseFilename);
  // The first load blocks the window's tab tree, so it must not queue behind
  // best-effort work: under load that left a window unbound for minutes.
  persistence_task_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
  return true;
}

void SessionBridge::BeginTabTreeLoad() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(persistence_task_runner_);
  persistence_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&SessionBridge::LoadTabTreeSnapshot,
                     tab_tree_database_path_),
      base::BindOnce(&SessionBridge::OnTabTreeLoaded,
                     weak_ptr_factory_.GetWeakPtr()));
}

void SessionBridge::OnTabTreeLoaded(TabTreeLoadResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !tab_tree_store_) {
    return;
  }

  if (result.status == TabTreeLoadStatus::kLoaded) {
    std::vector<tab_tree::Workspace> active_workspaces;
    if (tab_tree_store_->ReplacePersistenceSnapshot(result.snapshot) !=
            tab_tree::TabTreeStore::Result::kOk ||
        tab_tree_store_->GetWorkspaces(&active_workspaces) !=
            tab_tree::TabTreeStore::Result::kOk ||
        active_workspaces.empty() ||
        !workspace_service_->ReplaceWorkspaces(active_workspaces)) {
      LOG(ERROR) << "Ahoi tab-tree snapshot could not be restored";
      persistence_enabled_ = false;
    } else {
      durable_tree_snapshot_ = result.snapshot;
    }
  } else if (result.status == TabTreeLoadStatus::kFailed) {
    // Keep the browser usable but never overwrite a database that failed
    // validation. Recovery/import UI can make that decision explicitly.
    LOG(ERROR) << "Ahoi tab-tree database could not be loaded";
    persistence_enabled_ = false;
  }

  recovery_notice_ = result.notice;
  if (!persistence_enabled_ &&
      recovery_notice_.result != session::TabTreeRecoveryResult::kTooNewSchema) {
    recovery_notice_.result = session::TabTreeRecoveryResult::kFilesystemError;
  }
  tab_tree_ready_ = true;
  if (!FinishRuntimeInitialization()) {
    shutting_down_ = true;
    tab_tree_ready_ = false;
  } else if (result.status == TabTreeLoadStatus::kMissing) {
    ScheduleTabTreePersistence();
  }

  if (ready_callback_for_testing_) {
    std::move(ready_callback_for_testing_).Run();
  }
}

session::TabTreeRecoveryNotice SessionBridge::TakeRecoveryNotice() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return std::exchange(recovery_notice_, session::TabTreeRecoveryNotice{});
}

bool SessionBridge::FinishRuntimeInitialization() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (session::ShouldUseWorkspaceWebsiteSessions(profile_->GetPrefs())) {
    const std::vector<base::Uuid> existing_workspace_ids =
        OrderedWorkspaceIdsForSession();
    if (!session::InitializeWebsiteSessionBindings(
            profile_->GetPrefs(), base::span(existing_workspace_ids))) {
      // A damaged local binding must not silently turn a future isolated
      // Workspace into the default cookie jar. Navigation resolution will fail
      // closed, while the existing tree and recovery data remain untouched.
      LOG(ERROR) << "Ahoi website-session bindings could not be initialized";
    }
  }
  ProfileBrowserCollection* browser_collection =
      ProfileBrowserCollection::GetForProfile(profile_);
  if (!browser_collection) {
    return false;
  }

  tab_tree_store_->AddObserver(this);
  workspace_service_->AddObserver(this);
  browser_collection_observation_.Observe(browser_collection);
  browser_collection->ForEach(
      [this](BrowserWindowInterface* browser) {
        TrackBrowser(browser);
        return true;
      },
      BrowserCollection::Order::kCreation,
      /*enumerate_new_browsers=*/true);
  ReconcileWorkspaces();
  // SessionRestore can create windows and tabs before the asynchronous Ahoi
  // tree snapshot has loaded. Apply their metadata only now, against the
  // authoritative workspace/node identities rather than the bootstrap store.
  ApplyPendingSessionMetadata();
  workspace_structure_controller_ =
      std::make_unique<session::WorkspaceStructureController>(this, profile_);
  workspace_structure_controller_->Initialize();
  runtime_presentation_changed_callbacks_.Notify();
  command_service_->SetPendingRefreshCallback(base::BindRepeating(
      &SessionBridge::FlushPendingCommandItems, weak_ptr_factory_.GetWeakPtr()));
  PublishCommandItems();
  NotifyTabTreeSnapshotChanged();
  // After every browser and tab is tracked: finish removals of deleted
  // Workspaces' website-session partitions (handoff 003, WS-DEL-03/04).
  ResumeWebsiteSessionRemovals();
  // ADR 0011 step 2: keep one visible window per hand-over across restarts.
  session::RestoreHandOverAfterStartup(profile_);
  if (const std::optional<session::IsolatedProfileEntry> isolated =
          FindIsolatedProfileEntry()) {
    if (isolated->state == session::IsolatedProfileState::kConverting) {
      ContinueWorkspaceConversion(isolated->profile_dir);
    } else if (isolated->state == session::IsolatedProfileState::kCreating &&
               WorkspaceExists(
                   session::FoundingWorkspace(*isolated).workspace_id)) {
      ScheduleTabTreePersistence();
      session::SetIsolatedProfileState(g_browser_process->local_state(),
                                       isolated->profile_dir,
                                       session::IsolatedProfileState::kActive);
    }
  } else {
    session::SweepIsolatedProfileRegistry();
  }
  return true;
}

std::optional<session::IsolatedProfileEntry>
SessionBridge::FindIsolatedProfileEntry() const {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state || !profile_) {
    return std::nullopt;
  }
  return session::FindIsolatedProfile(
      local_state, profile_->GetPath().BaseName().AsUTF8Unsafe());
}

void SessionBridge::ScheduleTabTreePersistence() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!applying_synced_tree_snapshot_) {
    CancelPendingSyncedTabTreeApply();
  }
  if (!tab_tree_ready_ || !persistence_enabled_ || shutting_down_) {
    return;
  }
  // Bounded from the first change: a page that keeps changing its title would
  // otherwise postpone the save, and with it every capture, without end.
  if (persistence_timer_.IsRunning()) {
    return;
  }
  persistence_timer_.Start(FROM_HERE, base::Milliseconds(250),
                           base::BindOnce(&SessionBridge::PersistTabTreeNow,
                                          weak_ptr_factory_.GetWeakPtr()));
}

void SessionBridge::PersistTabTreeNow() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CancelPendingSyncedTabTreeApply();
  if (!tab_tree_store_ || !persistence_enabled_ || !persistence_task_runner_) {
    return;
  }
  tab_tree::TabTreeStore::PersistenceSnapshot snapshot;
  if (tab_tree_store_->ExportPersistenceSnapshot(&snapshot) !=
      tab_tree::TabTreeStore::Result::kOk) {
    LOG(ERROR) << "Ahoi tab-tree snapshot could not be exported";
    return;
  }
  auto persist = base::BindOnce(&SessionBridge::PersistTabTreeSnapshot,
                                tab_tree_database_path_, snapshot);
  auto reply =
      base::BindOnce(&SessionBridge::OnLocalTabTreePersisted,
                     weak_ptr_factory_.GetWeakPtr(), std::move(snapshot));
  if (!persistence_task_runner_->PostTaskAndReplyWithResult(
          FROM_HERE, std::move(persist), std::move(reply))) {
    durable_tree_snapshot_.reset();
    LOG(ERROR) << "Ahoi tab-tree persistence could not be scheduled";
  }
}

void SessionBridge::NotifyTabTreeSnapshotChanged() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (applying_synced_tree_snapshot_) {
    return;
  }
  CancelPendingSyncedTabTreeApply();
  tab_tree::TabTreeSnapshot snapshot;
  if (ExportTabTreeSnapshot(&snapshot)) {
    tab_tree_snapshot_changed_callbacks_.Notify(snapshot);
  }
}

// static
bool SessionBridge::PersistTabTreeSnapshot(
    const base::FilePath& path,
    tab_tree::TabTreeStore::PersistenceSnapshot snapshot) {
  tab_tree::TabTreeStore store;
  if (!store.Initialize(path)) {
    LOG(ERROR) << "Ahoi tab-tree persistence could not open its store";
    return false;
  }
  const tab_tree::TabTreeStore::Result result =
      store.ReplacePersistenceSnapshot(snapshot);
  if (result != tab_tree::TabTreeStore::Result::kOk) {
    // Record only the failure class, never profile paths or saved-page data.
    LOG(ERROR) << "Ahoi tab-tree persistence failed: "
               << static_cast<int>(result);
    return false;
  }
  return true;
}

void SessionBridge::RunWhenReadyForTesting(base::OnceClosure callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(callback);
  if (tab_tree_ready_ || shutting_down_) {
    std::move(callback).Run();
    return;
  }
  CHECK(!ready_callback_for_testing_);
  ready_callback_for_testing_ = std::move(callback);
}

void SessionBridge::FlushPersistenceForTesting(base::OnceClosure callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(callback);
  FlushPersistenceForBackup(base::BindOnce(
      [](base::OnceClosure done, bool) { std::move(done).Run(); },
      std::move(callback)));
}

void SessionBridge::FlushPersistenceForBackup(
    base::OnceCallback<void(bool)> callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CancelPendingSyncedTabTreeApply();
  CHECK(callback);
  persistence_timer_.Stop();
  if (!tab_tree_store_ || !persistence_enabled_ || !persistence_task_runner_) {
    std::move(callback).Run(false);
    return;
  }
  tab_tree::TabTreeStore::PersistenceSnapshot snapshot;
  if (tab_tree_store_->ExportPersistenceSnapshot(&snapshot) !=
      tab_tree::TabTreeStore::Result::kOk) {
    std::move(callback).Run(false);
    return;
  }
  auto persist = base::BindOnce(&SessionBridge::PersistTabTreeSnapshot,
                                tab_tree_database_path_, snapshot);
  auto [done, rejected] = base::SplitOnceCallback(std::move(callback));
  auto reply = base::BindOnce(
      [](base::WeakPtr<SessionBridge> bridge,
         tab_tree::TabTreeStore::PersistenceSnapshot snapshot,
         base::OnceCallback<void(bool)> done, bool success) {
        if (bridge) {
          bridge->OnLocalTabTreePersisted(std::move(snapshot), success);
        }
        std::move(done).Run(success);
      },
      weak_ptr_factory_.GetWeakPtr(), std::move(snapshot), std::move(done));
  if (!persistence_task_runner_->PostTaskAndReplyWithResult(
          FROM_HERE, std::move(persist), std::move(reply))) {
    durable_tree_snapshot_.reset();
    std::move(rejected).Run(false);
  }
}

base::CallbackListSubscription
SessionBridge::AddRuntimePresentationChangedCallback(
    base::RepeatingClosure callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return runtime_presentation_changed_callbacks_.Add(std::move(callback));
}

void SessionBridge::RequestLocalTabCapture() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_) {
    return;
  }
  // Every BrowserSidebarHostView is subscribed to this profile-scoped list.
  // Its refresh reads the current TabStripModel before publishing, so an
  // opt-in can never repopulate sync from a cache retained while disabled.
  runtime_presentation_changed_callbacks_.Notify();
}

base::CallbackListSubscription SessionBridge::AddTabTreeSnapshotChangedCallback(
    base::RepeatingCallback<void(const tab_tree::TabTreeSnapshot&)> callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(callback);
  base::RepeatingCallback<void(const tab_tree::TabTreeSnapshot&)> initial =
      callback;
  auto subscription =
      tab_tree_snapshot_changed_callbacks_.Add(std::move(callback));
  tab_tree::TabTreeSnapshot snapshot;
  if (ExportTabTreeSnapshot(&snapshot)) {
    initial.Run(snapshot);
  }
  return subscription;
}

bool SessionBridge::ExportTabTreeSnapshot(tab_tree::TabTreeSnapshot* snapshot) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return snapshot && tab_tree_ready_ && !shutting_down_ && tab_tree_store_ &&
         tab_tree_store_->ExportSnapshot(snapshot) ==
             tab_tree::TabTreeStore::Result::kOk;
}

tab_tree::TabTreeStore::Result SessionBridge::ApplySyncedTabTreeSnapshot(
    tab_tree::TabTreeSnapshot snapshot) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!tab_tree_ready_ || shutting_down_ || !tab_tree_store_) {
    return tab_tree::TabTreeStore::Result::kNotInitialized;
  }
  tab_tree::TabTreeSnapshot current;
  if (tab_tree_store_->ExportSnapshot(&current) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return tab_tree::TabTreeStore::Result::kDatabaseError;
  }
  snapshot.undo_operations = current.undo_operations;
  if (std::ranges::none_of(snapshot.workspaces, [](const auto& workspace) {
        return !workspace.tombstone;
      })) {
    return tab_tree::TabTreeStore::Result::kInvalidArgument;
  }
  if (snapshot == current) {
    return tab_tree::TabTreeStore::Result::kOk;
  }
  const tab_tree::TabTreeStore::Result result =
      tab_tree_store_->ReplaceWithSnapshot(snapshot);
  if (result != tab_tree::TabTreeStore::Result::kOk ||
      !PublishSyncedTabTreeSnapshot()) {
    return result == tab_tree::TabTreeStore::Result::kOk
               ? tab_tree::TabTreeStore::Result::kDatabaseError
               : result;
  }
  return tab_tree::TabTreeStore::Result::kOk;
}

bool SessionBridge::PublishSyncedTabTreeSnapshot() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!RefreshWorkspaceSnapshot()) {
    return false;
  }
  for (auto it = node_tabs_.begin(); it != node_tabs_.end();) {
    tabs::TabInterface* tab = it->second.get();
    if (!tab) {
      it = node_tabs_.erase(it);
      continue;
    }
    tab_tree::TreeNode node;
    if (tab_tree_store_->GetNode(it->first, &node) !=
            tab_tree::TabTreeStore::Result::kOk ||
        node.tombstone) {
      HandleTombstonedTabBinding(tab, it->first, /*invalidate_binding=*/true);
      it = node_tabs_.begin();
      continue;
    }
    auto runtime = runtime_tabs_.find(tab);
    if (runtime != runtime_tabs_.end()) {
      runtime->second.is_temporary = node.is_temporary;
      runtime->second.workspace_id = node.workspace_id;
      PersistTabSessionMetadata(tab);
    }
    ++it;
  }
  ReconcileWorkspaces();
  ScheduleTabTreePersistence();
  ScheduleCommandItemsPublish();
  runtime_presentation_changed_callbacks_.Notify();
  NotifyTabTreeSnapshotChanged();
  return true;
}

bool SessionBridge::OpenNormalTabFromRemoteCommand(
    const GURL& url,
    std::optional<base::Uuid> workspace_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!tab_tree_ready_ || shutting_down_ || windows_.empty() ||
      !url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty() ||
      url.has_username() || url.has_password() ||
      (workspace_id && !WorkspaceExists(*workspace_id))) {
    return false;
  }
  BrowserWindowInterface* browser = windows_.begin()->first;
  if (workspace_id && !SetActiveWorkspaceForWindow(
                          browser, *workspace_id,
                          WorkspaceActivationSource::kDataReconciliation)) {
    return false;
  }
  browser->OpenGURL(url, WindowOpenDisposition::kNewForegroundTab);
  if (browser->GetWindow()) {
    browser->GetWindow()->Activate();
  }
  return true;
}

namespace {

std::string RuntimeStableId(std::string_view local_stable_key) {
  const size_t separator = local_stable_key.rfind(':');
  if (separator == std::string_view::npos ||
      separator + 1 == local_stable_key.size()) {
    return {};
  }
  return base::StrCat({"runtime:", local_stable_key.substr(separator + 1)});
}

}  // namespace

bool SessionBridge::ActivateTabInItsWorkspace(
    tabs::TabInterface* tab,
    WorkspaceActivationSource source,
    bool user_gesture) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TabStripModel* model = tab ? FindTabStripModelForTab(tab) : nullptr;
  auto browser = model ? model_windows_.find(model) : model_windows_.end();
  if (!model || browser == model_windows_.end() ||
      model->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
    return false;
  }
  const std::optional<base::Uuid> workspace = GetWorkspaceForTab(tab);
  if (workspace.has_value() &&
      workspace != GetActiveWorkspaceForWindow(browser->second) &&
      !SetActiveWorkspaceForWindow(browser->second, *workspace, source)) {
    return false;
  }
  // The Workspace switch may have activated that Workspace's last tab;
  // re-resolve the index before selecting the requested one.
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return false;
  }
  model->ActivateTabAt(
      index,
      TabStripUserGestureDetails(
          user_gesture ? TabStripUserGestureDetails::GestureType::kKeyboard
                       : TabStripUserGestureDetails::GestureType::kNone));
  return true;
}

bool SessionBridge::FocusNormalTabFromRemoteCommand(
    std::string_view local_stable_key) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::string stable_id = RuntimeStableId(local_stable_key);
  tabs::TabInterface* tab = FindTabForOpenTabStableId(stable_id);
  TabStripModel* model = tab ? FindTabStripModelForTab(tab) : nullptr;
  if (!ActivateTabInItsWorkspace(tab,
                                 WorkspaceActivationSource::kDataReconciliation,
                                 /*user_gesture=*/false)) {
    return false;
  }
  auto browser = model_windows_.find(model);
  if (browser != model_windows_.end() && browser->second->GetWindow()) {
    browser->second->GetWindow()->Activate();
  }
  return true;
}

bool SessionBridge::CloseNormalTabFromRemoteCommand(
    std::string_view local_stable_key) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::string stable_id = RuntimeStableId(local_stable_key);
  tabs::TabInterface* tab = FindTabForOpenTabStableId(stable_id);
  TabStripModel* model = tab ? FindTabStripModelForTab(tab) : nullptr;
  const int index =
      model && tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (index == TabStripModel::kNoTab) {
    return false;
  }
  model->CloseWebContentsAt(index,
                            TabCloseTypes::CLOSE_USER_GESTURE |
                                TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  return true;
}

}  // namespace ahoi
