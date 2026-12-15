// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// ADR 0015 V6.3 (#30): "Mit Profil verknüpfen …" and "Verknüpfung lösen".
// Both reuse the conversion's hand-over (session_bridge_workspace_conversion
// .cc): ask the pages, export the structure, import it on the receiving side,
// delete the source only after the import succeeded. Logins never move.

#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/portable_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"

namespace ahoi {

namespace {

// Like the conversion: the receiving structure controller may still settle.
constexpr int kLinkImportAttempts = 40;
constexpr base::TimeDelta kLinkImportRetry = base::Milliseconds(250);

// A live Workspace of the same name here would make the import a conflict;
// an arriving Workspace gets the first free "<name> 2", "<name> 3", ...
void GiveArrivingWorkspacesFreeNames(
    const std::vector<tab_tree::Workspace>& current,
    session::PortableWorkspaceStructure* structure) {
  std::set<std::u16string> taken;
  std::set<base::Uuid> present;
  for (const tab_tree::Workspace& workspace : current) {
    present.insert(workspace.id);
    if (!workspace.tombstone) {
      taken.insert(workspace.name);
    }
  }
  for (auto& workspace : structure->tree.workspaces) {
    if (present.contains(workspace.id) || !taken.contains(workspace.name)) {
      taken.insert(workspace.name);
      continue;
    }
    for (int suffix = 2;; ++suffix) {
      std::u16string candidate =
          workspace.name + u" " + base::NumberToString16(suffix);
      if (!taken.contains(candidate)) {
        workspace.name = std::move(candidate);
        break;
      }
    }
    taken.insert(workspace.name);
  }
}

}  // namespace

void SessionBridge::LinkWorkspaceToProfile(
    const base::Uuid& workspace_id,
    std::string target_profile_dir,
    session::LinkedWorkspaceDeletion confirmed,
    BrowserWindowInterface* source,
    base::OnceCallback<void(WorkspaceConversionResult)> done) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  const std::optional<session::IsolatedProfileEntry> own =
      FindIsolatedProfileEntry();
  const std::optional<session::IsolatedProfileEntry> target =
      target_profile_dir.empty()
          ? std::nullopt
          : session::FindIsolatedProfile(local_state, target_profile_dir);
  // Unlinking leaves a separated Profile; linking joins another active one.
  const bool available =
      target_profile_dir.empty()
          ? own.has_value()
          : target && target->state == session::IsolatedProfileState::kActive &&
                (!own || own->profile_dir != target_profile_dir);
  if (!local_state || !available || workspace_conversion_running_) {
    std::move(done).Run(WorkspaceConversionResult::kUnavailable);
    return;
  }
  workspace_link_source_ =
      source ? source->GetWeakPtr() : base::WeakPtr<BrowserWindowInterface>();
  HandOverWorkspace(workspace_id, std::move(target_profile_dir), confirmed,
                    std::move(done));
}

void SessionBridge::ImportLinkedWorkspace(
    session::PendingWorkspaceConversion pending,
    int attempt) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (workspace_service_) {
    GiveArrivingWorkspacesFreeNames(workspace_service_->ordered_workspaces(),
                                    &pending.structure);
  }
  const session::PortableWorkspaceStructure structure = pending.structure;
  CommitPortableWorkspaceImport(
      structure, base::BindRepeating([] { return true; }),
      base::BindOnce(
          [](base::WeakPtr<SessionBridge> bridge,
             session::PendingWorkspaceConversion pending, int attempt,
             PortableImportResult result) {
            if (!bridge) {
              std::move(pending.done).Run(false);
              return;
            }
            if (result == PortableImportResult::kUnavailable &&
                attempt + 1 < kLinkImportAttempts && bridge->is_operational()) {
              base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                  FROM_HERE,
                  base::BindOnce(&SessionBridge::ImportLinkedWorkspace, bridge,
                                 std::move(pending), attempt + 1),
                  kLinkImportRetry);
              return;
            }
            // Only a real import lets the source delete its copy; "no
            // changes" would mean the Workspace is not here.
            const bool imported = result == PortableImportResult::kImported &&
                                  !pending.structure.tree.workspaces.empty();
            if (!imported) {
              LOG(ERROR) << "Ahoi could not import a linked Workspace: "
                         << static_cast<int>(result);
              std::move(pending.done).Run(false);
              return;
            }
            std::ignore = bridge->SetWorkspaceArchivePolicy(
                pending.structure.tree.workspaces.front().id,
                pending.archive_policy);
            bridge->ScheduleTabTreePersistence();
            std::move(pending.done).Run(true);
          },
          weak_ptr_factory_.GetWeakPtr(), std::move(pending), attempt));
}

}  // namespace ahoi
