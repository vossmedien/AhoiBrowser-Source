// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// ADR 0011 step 2 (handoff 052): converting a Workspace of the main Profile
// into a fully separated Workspace. Source side: ask, export, hand off,
// delete after success. Receiving side: import, reopen, report.

#include <algorithm>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/linked_profile_runtime.h"
#include "ahoi/browser/session/portable_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_internal.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/session/workspace_structure_state.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi {

namespace {

// The receiving Profile's structure controller may still be settling its
// first commit; the import is retried briefly instead of failing.
constexpr int kConversionImportAttempts = 40;
constexpr base::TimeDelta kConversionImportRetry = base::Milliseconds(250);

}  // namespace

void SessionBridge::ConvertWorkspaceToIsolated(
    const base::Uuid& workspace_id,
    base::OnceCallback<void(WorkspaceConversionResult)> done) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // A separated Profile's Workspace leaves it through "Verknüpfung lösen"
  // (LinkWorkspaceToProfile()).
  if (FindIsolatedProfileEntry()) {
    std::move(done).Run(WorkspaceConversionResult::kUnavailable);
    return;
  }
  workspace_link_source_.reset();
  HandOverWorkspace(workspace_id, std::string(),
                    session::LinkedWorkspaceDeletion::kStructureOnly,
                    std::move(done));
}

void SessionBridge::HandOverWorkspace(
    const base::Uuid& workspace_id,
    std::string target_dir,
    session::LinkedWorkspaceDeletion confirmed,
    base::OnceCallback<void(WorkspaceConversionResult)> done) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const bool known = workspace_service_ &&
                     std::ranges::any_of(
                         workspace_service_->ordered_workspaces(),
                         [&workspace_id](const tab_tree::Workspace& workspace) {
                           return workspace.id == workspace_id;
                         });
  // The main Profile keeps at least one Workspace. A separated Profile gives
  // its last one away only when it is linked into another Profile and the
  // user confirmed that this Profile is then deleted (ADR 0015, K3).
  const bool may_empty =
      FindIsolatedProfileEntry() && !target_dir.empty() &&
      confirmed == session::LinkedWorkspaceDeletion::kDeleteProfile;
  if (shutting_down_ || !tab_tree_ready_ || !tab_tree_store_ || !known ||
      (workspace_service_->ordered_workspaces().size() < 2 && !may_empty) ||
      workspace_conversion_running_ || workspace_deletion_close_) {
    std::move(done).Run(WorkspaceConversionResult::kUnavailable);
    return;
  }
  std::vector<content::WebContents*> pages;
  std::vector<GURL> reopen_urls;
  for (const auto& [tab, runtime] : runtime_tabs_) {
    content::WebContents* contents = runtime.web_contents.get();
    if (runtime.workspace_id != workspace_id || !contents) {
      continue;
    }
    pages.push_back(contents);
    // Saved pages move as rows of the tree; an open temporary page has no
    // row and comes along as a new page. Sessions do not move with it.
    if (runtime.is_temporary) {
      const GURL url = session_internal::GetRuntimeTabUrl(contents);
      if (url.is_valid() && !url.IsAboutBlank()) {
        reopen_urls.push_back(url);
      }
    }
  }
  workspace_conversion_running_ = true;
  if (pages.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SessionBridge::OnConversionPagesAnswered,
                                  weak_ptr_factory_.GetWeakPtr(), workspace_id,
                                  std::move(target_dir), confirmed,
                                  std::move(reopen_urls), std::move(done),
                                  /*all_agreed=*/true));
    return;
  }
  workspace_conversion_close_ = session::GroupPageClose::Ask(
      std::move(pages),
      base::BindOnce(&SessionBridge::OnConversionPagesAnswered,
                     weak_ptr_factory_.GetWeakPtr(), workspace_id,
                     std::move(target_dir), confirmed, std::move(reopen_urls),
                     std::move(done)));
}

void SessionBridge::OnConversionPagesAnswered(
    base::Uuid workspace_id,
    std::string target_dir,
    session::LinkedWorkspaceDeletion confirmed,
    std::vector<GURL> reopen_urls,
    base::OnceCallback<void(WorkspaceConversionResult)> done,
    bool all_agreed) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto fail = [this](WorkspaceConversionResult result,
                           base::OnceCallback<void(WorkspaceConversionResult)>
                               done) {
    workspace_conversion_close_.reset();
    workspace_conversion_running_ = false;
    std::move(done).Run(result);
  };
  if (!all_agreed || shutting_down_) {
    // A veto leaves the Workspace, its pages and every store unchanged.
    fail(WorkspaceConversionResult::kCancelled, std::move(done));
    return;
  }
  tab_tree::TabTreeSnapshot snapshot;
  const std::optional<std::string> encoded_state =
      tab_tree_store_ ? tab_tree_store_->ReadWorkspaceStructureState()
                      : std::nullopt;
  if (!ExportTabTreeSnapshot(&snapshot) || !encoded_state) {
    fail(WorkspaceConversionResult::kFailed, std::move(done));
    return;
  }
  session::WorkspaceStructureState structure;
  if (!encoded_state->empty()) {
    std::optional<session::WorkspaceStructureState> decoded =
        session::DecodeWorkspaceStructureState(*encoded_state);
    if (!decoded) {
      fail(WorkspaceConversionResult::kFailed, std::move(done));
      return;
    }
    structure = std::move(*decoded);
  }
  std::optional<session::PortableWorkspaceStructure> chosen =
      session::SelectPortableWorkspaceStructure(
          snapshot, structure, {workspace_id},
          /*include_temporary_pages=*/false, /*include_archives=*/true);
  if (!chosen || chosen->tree.workspaces.size() != 1 ||
      chosen->tree.workspaces.front().id != workspace_id) {
    fail(WorkspaceConversionResult::kFailed, std::move(done));
    return;
  }
  const tab_tree::PortableWorkspace source = chosen->tree.workspaces.front();
  const std::optional<session::IsolatedProfileEntry> own =
      FindIsolatedProfileEntry();
  // The process-wide position: a main Workspace's tree key, a linked one's
  // registry key.
  std::string sort_key = source.sort_key;
  for (const session::LinkedWorkspace& member :
       own ? session::IsolatedProfileMembers(*own)
           : std::vector<session::LinkedWorkspace>()) {
    if (member.workspace_id == workspace_id) {
      sort_key = member.sort_key;
    }
  }
  session::PendingWorkspaceConversion pending;
  pending.archive_policy = source.archive_policy;
  pending.reopen_urls = std::move(reopen_urls);
  pending.done = base::BindOnce(&SessionBridge::OnWorkspaceConverted,
                                weak_ptr_factory_.GetWeakPtr(), workspace_id,
                                confirmed, std::move(done));
  const session::LinkedWorkspace member{.workspace_id = workspace_id,
                                        .name = source.name,
                                        .icon = source.icon,
                                        .accent_argb = source.accent_argb,
                                        .sort_key = sort_key};
  if (!target_dir.empty()) {
    // ADR 0015 (#30): into an existing Profile, whose tree has no seed.
    pending.structure = std::move(*chosen);
    session::LinkIntoIsolatedProfile(target_dir, member, std::move(pending),
                                     workspace_link_source_.get());
    return;
  }
  // The new Profile seeds this Workspace from its registry entry (name, icon,
  // accent) with the bootstrap key "0" and the default archive policy. The
  // imported record must be identical to that seed, or the import is a
  // conflict; the policy is applied after the import, and the process-wide
  // position is the registry entry's `sort_key`.
  chosen->tree.workspaces.front().sort_key = "0";
  chosen->tree.workspaces.front().archive_policy =
      tab_tree::Workspace().archive_policy;
  pending.structure = std::move(*chosen);
  session::IsolatedProfileEntry presentation{.workspace_id = workspace_id,
                                             .name = source.name,
                                             .icon = source.icon,
                                             .accent_argb = source.accent_argb,
                                             .sort_key = sort_key};
  if (own) {
    // ADR 0015 (K3) "Verknüpfung lösen": the new Profile gets an id of its
    // own, so it never claims this Profile's sync zone; the Workspace keeps
    // its id as the new Profile's founding member, pending until released.
    presentation.workspace_id = base::Uuid::GenerateRandomV4();
    session::LinkedWorkspace founding = member;
    founding.pending = true;
    presentation.workspaces = std::vector<session::LinkedWorkspace>{founding};
    session::BeginLinkHandOver(workspace_id);
  }
  session::ConvertToIsolatedWorkspace(presentation, std::move(pending));
}

void SessionBridge::OnWorkspaceConverted(
    base::Uuid workspace_id,
    session::LinkedWorkspaceDeletion confirmed,
    base::OnceCallback<void(WorkspaceConversionResult)> done,
    bool imported) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::unique_ptr<session::GroupPageClose> group =
      std::move(workspace_conversion_close_);
  workspace_conversion_running_ = false;
  workspace_link_source_.reset();
  if (!imported || shutting_down_) {
    // The new Profile deletes itself, or the receiving Profile dropped its
    // pending member; the source stays as it was.
    session::EndLinkHandOver(workspace_id);
    std::move(done).Run(WorkspaceConversionResult::kFailed);
    return;
  }
  // ADR 0015 (K3): a separated Profile that gave its last Workspace away is
  // deleted below instead of emptying its tree. Other Workspaces may have left
  // it since the question; that never widens what the user confirmed.
  const std::optional<session::IsolatedProfileEntry> own =
      FindIsolatedProfileEntry();
  const bool delete_own_profile =
      own && workspace_service_ &&
      session::LimitToConfirmedDeletion(
          confirmed,
          session::PlanLinkedWorkspaceDeletion(
              own, workspace_service_->ordered_workspaces(), workspace_id)) ==
          session::LinkedWorkspaceDeletion::kDeleteProfile;
  if (!delete_own_profile) {
    const tab_tree::TabTreeStore::Result result = CommitWorkspaceDeletion(
        workspace_id,
        session::FindWebsiteSessionBinding(profile_->GetPrefs(), workspace_id));
    if (result != tab_tree::TabTreeStore::Result::kOk) {
      LOG(ERROR) << "Ahoi converted a Workspace but could not remove its "
                    "source";
      session::EndLinkHandOver(workspace_id);
      std::move(done).Run(WorkspaceConversionResult::kFailed);
      return;
    }
  }
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (delete_own_profile) {
    // K3: the Profile is journaled before its last Workspace settles in the
    // other one, so neither a veto nor a crash leaves a hidden Profile with
    // its logins behind (the user confirmed its deletion with the link).
    session::MarkIsolatedProfileForDeletion(profile_->GetPath());
  }
  if (own && local_state) {
    session::RemoveWorkspaceFromIsolatedProfile(local_state, own->profile_dir,
                                                workspace_id);
  }
  session::SettleLinkedWorkspace(workspace_id);
  if (local_state) {
    local_state->CommitPendingWrite();
  }
  // The agreed pages close without a second question.
  if (group) {
    group->ClosePages();
  }
  if (delete_own_profile) {
    session::DeleteIsolatedWorkspaceProfile(profile_, base::DoNothing());
  }
  std::move(done).Run(WorkspaceConversionResult::kConverted);
}

void SessionBridge::ContinueWorkspaceConversion(
    const std::string& profile_dir) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::optional<session::PendingWorkspaceConversion> pending =
      session::TakePendingWorkspaceConversion(profile_dir);
  if (!pending) {
    // Interrupted by a restart before the import finished: the source still
    // exists in the main Profile, so this half-converted Profile goes.
    LOG(WARNING) << "Ahoi drops an interrupted Workspace conversion";
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SessionBridge> bridge) {
                         if (bridge) {
                           session::DeleteIsolatedWorkspaceProfile(
                               bridge->profile_, base::DoNothing());
                         }
                       },
                       weak_ptr_factory_.GetWeakPtr()));
    return;
  }
  ImportConvertedWorkspace(std::move(*pending), /*attempt=*/0);
}

void SessionBridge::ImportConvertedWorkspace(
    session::PendingWorkspaceConversion pending,
    int attempt) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const session::PortableWorkspaceStructure structure = pending.structure;
  CommitPortableWorkspaceImport(
      structure, base::BindRepeating([] { return true; }),
      base::BindOnce(&SessionBridge::OnConvertedWorkspaceImported,
                     weak_ptr_factory_.GetWeakPtr(), std::move(pending),
                     attempt));
}

void SessionBridge::OnConvertedWorkspaceImported(
    session::PendingWorkspaceConversion pending,
    int attempt,
    PortableImportResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (result == PortableImportResult::kUnavailable &&
      attempt + 1 < kConversionImportAttempts && !shutting_down_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&SessionBridge::ImportConvertedWorkspace,
                       weak_ptr_factory_.GetWeakPtr(), std::move(pending),
                       attempt + 1),
        kConversionImportRetry);
    return;
  }
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  const std::optional<session::IsolatedProfileEntry> entry =
      FindIsolatedProfileEntry();
  const bool imported = result == PortableImportResult::kImported ||
                        result == PortableImportResult::kNoChanges;
  if (!imported || !entry || !local_state) {
    LOG(ERROR) << "Ahoi could not import a converted Workspace: "
               << static_cast<int>(result);
    std::move(pending.done).Run(false);
    session::DeleteIsolatedWorkspaceProfile(profile_, base::DoNothing());
    return;
  }
  // ADR 0015: the imported Workspace, which a Profile created by "Verknüpfung
  // lösen" carries under an id other than the Profile's.
  std::ignore = SetWorkspaceArchivePolicy(
      session::FoundingWorkspace(*entry).workspace_id, pending.archive_policy);
  session::SetIsolatedProfileState(local_state, entry->profile_dir,
                                   session::IsolatedProfileState::kActive);
  // An imported structure may carry several linked Workspaces (#67); they
  // join the registry now that the Profile is active.
  session::ReconcileLinkedProfileMembers(profile_);
  local_state->CommitPendingWrite();
  ScheduleTabTreePersistence();
  if (ProfileBrowserCollection* browsers =
          ProfileBrowserCollection::GetForProfile(profile_)) {
    BrowserWindowInterface* target = nullptr;
    browsers->ForEach(
        [&target](BrowserWindowInterface* browser) {
          if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            target = browser;
            return false;
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
    for (const GURL& url : pending.reopen_urls) {
      if (target) {
        target->OpenGURL(url, WindowOpenDisposition::kNewBackgroundTab);
      }
    }
  }
  std::move(pending.done).Run(true);
}

}  // namespace ahoi
