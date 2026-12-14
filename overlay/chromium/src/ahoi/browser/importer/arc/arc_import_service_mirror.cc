// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "ahoi/browser/importer/arc/arc_import_prefs.h"
#include "ahoi/browser/importer/arc/arc_import_service.h"
#include "ahoi/browser/importer/arc/arc_import_service_internal.h"
#include "ahoi/browser/importer/arc/arc_import_snapshot.h"
#include "ahoi/browser/importer/arc/arc_sidebar_mirror.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

namespace ahoi::importer::arc {

namespace {

constexpr base::TimeDelta kSidebarMirrorInterval = base::Seconds(2);
constexpr base::TimeDelta kSidebarMirrorRetryInterval = base::Seconds(30);

constexpr base::FilePath::CharType kArcUserData[] =
    FILE_PATH_LITERAL("User Data");

bool SidebarMirrorSourceUnchanged(const ArcSource& source,
                                  int64_t size,
                                  base::Time modified) {
  // Reject a path swap before trusting an unchanged file identity. A changed
  // path falls back to the full discovery, which repeats every safety check.
  if (base::IsLink(source.arc_root) ||
      base::IsLink(source.arc_root.DirName()) ||
      base::IsLink(source.arc_root.Append(kArcUserData)) ||
      base::IsLink(source.sidebar_file)) {
    return false;
  }
  base::File::Info info;
  if (!base::GetFileInfo(source.sidebar_file, &info)) {
    return false;
  }
  return !info.is_directory && !info.is_symbolic_link && info.size == size &&
         info.last_modified == modified;
}

size_t CountMatchingWorkspaces(const ArcImportPlan& plan,
                               const std::set<base::Uuid>& workspace_ids) {
  return static_cast<size_t>(std::ranges::count_if(
      plan.tree.workspaces, [&](const tab_tree::Workspace& workspace) {
        return workspace_ids.contains(workspace.id);
      }));
}

bool IsFatalMirrorStatus(ArcImportStatus status) {
  switch (status) {
    case ArcImportStatus::kNotFound:
    case ArcImportStatus::kInvalidPath:
    case ArcImportStatus::kUnsafeSymlink:
    case ArcImportStatus::kNotRegularFile:
    case ArcImportStatus::kRecoveryRequired:
      return true;
    default:
      return false;
  }
}

}  // namespace

ArcImportPlanOptions ArcImportService::ChooseMirrorLayout(
    const ArcImportSnapshot& snapshot,
    ArcImportPlanOptions fallback,
    const std::optional<std::set<base::Uuid>>& layout_candidates,
    ArcParseResult* parsed) {
  if (!layout_candidates) {
    return fallback;
  }
  ArcImportPlanOptions spaces;
  spaces.folders_as_workspaces = false;
  ArcParseResult spaces_parsed = ParseArcSnapshot(snapshot, spaces);
  ArcImportPlanOptions folders;
  folders.folders_as_workspaces = true;
  ArcParseResult folders_parsed = ParseArcSnapshot(snapshot, folders);
  const bool spaces_ok =
      spaces_parsed.status == ArcImportStatus::kOk && spaces_parsed.plan;
  const bool folders_ok =
      folders_parsed.status == ArcImportStatus::kOk && folders_parsed.plan;
  if (!spaces_ok && !folders_ok) {
    *parsed = std::move(spaces_parsed);
    return spaces;
  }
  if (!spaces_ok) {
    *parsed = std::move(folders_parsed);
    return folders;
  }
  if (!folders_ok) {
    *parsed = std::move(spaces_parsed);
    return spaces;
  }
  const size_t spaces_matches =
      CountMatchingWorkspaces(*spaces_parsed.plan, *layout_candidates);
  const size_t folders_matches =
      CountMatchingWorkspaces(*folders_parsed.plan, *layout_candidates);
  const bool choose_folders =
      folders_matches > spaces_matches ||
      (folders_matches == spaces_matches && fallback.folders_as_workspaces);
  if (choose_folders) {
    *parsed = std::move(folders_parsed);
    return folders;
  }
  *parsed = std::move(spaces_parsed);
  return spaces;
}

bool ArcImportService::IsSidebarMirrorPrefRegistered() const {
  return profile_ && profile_->GetPrefs() &&
         profile_->GetPrefs()->FindPreference(
             kArcSidebarMirrorEnabledPref) != nullptr;
}

bool ArcImportService::IsSidebarMirrorLayoutInitialized() const {
  return IsSidebarMirrorPrefRegistered() &&
         profile_->GetPrefs()->GetBoolean(
             kArcSidebarMirrorLayoutInitializedPref);
}

std::vector<base::Uuid> ArcImportService::ReadSidebarMirrorWorkspaceIds()
    const {
  std::vector<base::Uuid> ids;
  if (!IsSidebarMirrorPrefRegistered()) {
    return ids;
  }
  for (const base::Value& value :
       profile_->GetPrefs()->GetList(kArcSidebarMirrorWorkspaceIdsPref)) {
    if (!value.is_string()) {
      continue;
    }
    const base::Uuid id = base::Uuid::ParseLowercase(value.GetString());
    if (id.is_valid()) {
      ids.push_back(id);
    }
  }
  return ids;
}

void ArcImportService::WriteSidebarMirrorWorkspaceIds(
    const std::vector<base::Uuid>& workspace_ids) {
  if (!IsSidebarMirrorPrefRegistered()) {
    return;
  }
  base::ListValue values;
  for (const base::Uuid& id : workspace_ids) {
    values.Append(id.AsLowercaseString());
  }
  profile_->GetPrefs()->SetList(kArcSidebarMirrorWorkspaceIdsPref,
                                std::move(values));
}

ArcSidebarMirrorState ArcImportService::GetSidebarMirrorState() const {
  ArcSidebarMirrorState state = sidebar_mirror_state_;
  if (!IsSidebarMirrorPrefRegistered()) {
    state.enabled = false;
    return state;
  }
  const PrefService* prefs = profile_->GetPrefs();
  state.enabled = prefs->GetBoolean(kArcSidebarMirrorEnabledPref);
  state.folders_as_workspaces =
      prefs->GetBoolean(kArcSidebarMirrorFoldersAsWorkspacesPref);
  state.managed_workspace_count = ReadSidebarMirrorWorkspaceIds().size();
  state.checking = state.enabled && !sidebar_mirror_pass_finished_;
  if (!state.enabled) {
    state.status = ArcImportStatus::kNoChanges;
    state.deferred_workspace_count = 0;
  }
  return state;
}

ArcSidebarMirrorState ArcImportService::SetSidebarMirrorEnabled(bool enabled) {
  if (!IsSidebarMirrorPrefRegistered()) {
    return GetSidebarMirrorState();
  }
  profile_->GetPrefs()->SetBoolean(kArcSidebarMirrorEnabledPref, enabled);
  if (!enabled) {
    StopSidebarMirror();
    return GetSidebarMirrorState();
  }
  StartSidebarMirror();
  OnSidebarMirrorTick();
  return GetSidebarMirrorState();
}

void ArcImportService::StartSidebarMirror() {
  if (!IsSidebarMirrorPrefRegistered()) {
    return;
  }
  sidebar_mirror_state_.enabled = true;
  sidebar_mirror_state_.folders_as_workspaces =
      profile_->GetPrefs()->GetBoolean(
          kArcSidebarMirrorFoldersAsWorkspacesPref);
  if (!sidebar_mirror_timer_.IsRunning()) {
    sidebar_mirror_timer_.Start(FROM_HERE, kSidebarMirrorInterval, this,
                                &ArcImportService::OnSidebarMirrorTick);
  }
}

void ArcImportService::StopSidebarMirror() {
  sidebar_mirror_timer_.Stop();
  ++sidebar_mirror_generation_;
  sidebar_mirror_busy_ = false;
  sidebar_mirror_state_.enabled = false;
  sidebar_mirror_state_.status = ArcImportStatus::kNoChanges;
  sidebar_mirror_state_.deferred_workspace_count = 0;
  sidebar_mirror_plan_.reset();
  sidebar_mirror_source_.reset();
  sidebar_mirror_source_size_ = -1;
  sidebar_mirror_source_modified_ = base::Time();
  sidebar_mirror_snapshot_token_.clear();
  sidebar_mirror_application_verified_ = false;
  sidebar_mirror_pass_finished_ = false;
  sidebar_mirror_retry_at_ = base::TimeTicks();
}

void ArcImportService::OnSidebarMirrorTick() {
  if (!IsSidebarMirrorPrefRegistered() ||
      !profile_->GetPrefs()->GetBoolean(kArcSidebarMirrorEnabledPref) ||
      !session_bridge_ || !session_bridge_->is_ready() ||
      operation_in_progress_ || sidebar_mirror_busy_) {
    return;
  }
  sidebar_mirror_state_.enabled = true;
  if (!sidebar_mirror_plan_ || !sidebar_mirror_source_) {
    if (base::TimeTicks::Now() >= sidebar_mirror_retry_at_) {
      BeginSidebarMirrorDiscovery(!IsSidebarMirrorLayoutInitialized());
    }
    return;
  }
  sidebar_mirror_busy_ = true;
  const uint64_t generation = ++sidebar_mirror_generation_;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&SidebarMirrorSourceUnchanged,
                     *sidebar_mirror_source_, sidebar_mirror_source_size_,
                     sidebar_mirror_source_modified_),
      base::BindOnce(&ArcImportService::OnSidebarMirrorSourceChecked,
                     weak_factory_.GetWeakPtr(), generation));
}

void ArcImportService::BeginSidebarMirrorDiscovery(bool choose_layout) {
  if (!IsSidebarMirrorPrefRegistered() ||
      !profile_->GetPrefs()->GetBoolean(kArcSidebarMirrorEnabledPref) ||
      !session_bridge_ || !session_bridge_->is_ready() ||
      operation_in_progress_) {
    sidebar_mirror_busy_ = false;
    return;
  }
  sidebar_mirror_busy_ = true;
  const uint64_t generation = ++sidebar_mirror_generation_;
  std::optional<std::set<base::Uuid>> layout_candidates;
  if (choose_layout && !IsSidebarMirrorLayoutInitialized()) {
    tab_tree::TabTreeSnapshot current;
    if (session_bridge_->ExportTabTreeSnapshot(&current)) {
      layout_candidates.emplace();
      for (const tab_tree::Workspace& workspace : current.workspaces) {
        if (!workspace.tombstone) {
          layout_candidates->insert(workspace.id);
        }
      }
    } else {
      choose_layout = false;
    }
  }
  ArcImportPlanOptions options;
  options.folders_as_workspaces = profile_->GetPrefs()->GetBoolean(
      kArcSidebarMirrorFoldersAsWorkspacesPref);
  // At best-effort priority the signature check of a large bundle takes many
  // minutes on a busy machine, while the switch still reports no result.
  // It starts with the profile and must not hold up quitting the browser; it
  // only reads files and returns its result by value.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(),
       sidebar_mirror_application_verified_ ? base::TaskPriority::BEST_EFFORT
                                            : base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&ArcImportService::DiscoverImportForMirror,
                     profile_->GetPath(), options,
                     /*allow_running_source=*/true,
                     sidebar_mirror_application_verified_,
                     std::move(layout_candidates)),
      base::BindOnce(&ArcImportService::OnSidebarMirrorDiscovery,
                     weak_factory_.GetWeakPtr(), generation, choose_layout));
}

void ArcImportService::OnSidebarMirrorSourceChecked(uint64_t generation,
                                                    bool unchanged) {
  if (generation != sidebar_mirror_generation_ ||
      sidebar_mirror_state_.enabled == false) {
    return;
  }
  if (unchanged) {
    ApplyCachedSidebarMirror();
    sidebar_mirror_busy_ = false;
    return;
  }
  if (base::TimeTicks::Now() < sidebar_mirror_retry_at_) {
    sidebar_mirror_busy_ = false;
    return;
  }
  BeginSidebarMirrorDiscovery(/*choose_layout=*/false);
}

void ArcImportService::OnSidebarMirrorDiscovery(uint64_t generation,
                                                bool choose_layout,
                                                DiscoveryResult result) {
  if (generation != sidebar_mirror_generation_ ||
      !sidebar_mirror_state_.enabled) {
    return;
  }
  sidebar_mirror_busy_ = false;
  sidebar_mirror_pass_finished_ = true;
  sidebar_mirror_state_.status = result.status;
  if (result.status != ArcImportStatus::kOk) {
    sidebar_mirror_retry_at_ =
        base::TimeTicks::Now() + kSidebarMirrorRetryInterval;
    if (IsFatalMirrorStatus(result.status)) {
      sidebar_mirror_source_.reset();
      sidebar_mirror_plan_.reset();
      sidebar_mirror_application_verified_ = false;
    }
    return;
  }
  sidebar_mirror_application_verified_ = true;
  if (!result.plan || !result.source) {
    sidebar_mirror_state_.status = ArcImportStatus::kTransactionFailed;
    return;
  }
  if (choose_layout) {
    profile_->GetPrefs()->SetBoolean(
        kArcSidebarMirrorFoldersAsWorkspacesPref,
        result.plan->options.folders_as_workspaces);
    profile_->GetPrefs()->SetBoolean(
        kArcSidebarMirrorLayoutInitializedPref, true);
  }
  sidebar_mirror_plan_ = std::move(*result.plan);
  sidebar_mirror_source_ = std::move(*result.source);
  sidebar_mirror_source_size_ = sidebar_mirror_source_->file_size;
  sidebar_mirror_source_modified_ = sidebar_mirror_source_->last_modified;
  sidebar_mirror_snapshot_token_ = std::move(result.snapshot_token);
  ApplyCachedSidebarMirror();
}

void ArcImportService::ApplyCachedSidebarMirror() {
  if (!sidebar_mirror_plan_ || !session_bridge_ ||
      !session_bridge_->is_ready()) {
    return;
  }
  tab_tree::TabTreeSnapshot current;
  if (!session_bridge_->ExportTabTreeSnapshot(&current)) {
    sidebar_mirror_state_.status = ArcImportStatus::kTransactionFailed;
    return;
  }
  ArcSidebarMirrorResult result = BuildArcSidebarMirrorSnapshot(
      current, *sidebar_mirror_plan_, ReadSidebarMirrorWorkspaceIds(),
      base::Time::Now());
  sidebar_mirror_state_.status = result.status;
  sidebar_mirror_state_.folders_as_workspaces =
      sidebar_mirror_plan_->options.folders_as_workspaces;
  sidebar_mirror_state_.managed_workspace_count =
      result.owned_workspace_ids.size();
  sidebar_mirror_state_.deferred_workspace_count =
      result.deferred_workspaces;
  if (result.status == ArcImportStatus::kNoChanges) {
    return;
  }
  if (result.status != ArcImportStatus::kOk ||
      session_bridge_->ApplySyncedTabTreeSnapshot(std::move(result.snapshot)) !=
          tab_tree::TabTreeStore::Result::kOk) {
    sidebar_mirror_state_.status = ArcImportStatus::kTransactionFailed;
    return;
  }
  WriteSidebarMirrorWorkspaceIds(result.owned_workspace_ids);
  sidebar_mirror_state_.status = ArcImportStatus::kOk;
}

}  // namespace ahoi::importer::arc
