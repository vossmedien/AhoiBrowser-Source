// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/session_actions.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/session/portable_workspace_bundle.h"
#include "ahoi/browser/session/portable_workspace_import_destination.h"
#include "ahoi/browser/session/portable_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_structure_state.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/web_contents.h"
#include "crypto/hash.h"

namespace ahoi::control::session_actions {
namespace {

// The window identity `window.list` publishes: the bridge's durable window UUID,
// a session-scoped fallback otherwise. Kept identical to read_actions.cc so both
// tools name the same window.
std::string WindowIdFor(BrowserWindowInterface* browser,
                        SessionBridge* bridge) {
  if (bridge) {
    if (const std::optional<base::Uuid> window_id =
            bridge->GetWindowId(browser)) {
      return window_id->AsLowercaseString();
    }
  }
  return "session:" + base::NumberToString(browser->GetSessionID().id());
}

// Rejects symlinked paths and anything outside the portable size limit, the same
// boundary the settings import uses before decoding a file.
bool ReadPortableFile(const base::FilePath& path,
                      std::string* bytes,
                      ControlResult* error) {
  if (!base::PathExists(path)) {
    *error = ControlResult::Error("not_found", "file does not exist");
    return false;
  }
  for (base::FilePath cursor = path; !cursor.empty();
       cursor = cursor.DirName()) {
    if (base::IsLink(cursor)) {
      *error = ControlResult::Error("invalid_params",
                                    "symlinked paths are not accepted");
      return false;
    }
    if (cursor.DirName() == cursor) {
      break;
    }
  }
  base::File::Info info;
  if (!base::GetFileInfo(path, &info) || info.is_directory || info.size <= 0 ||
      info.size > static_cast<int64_t>(
                       session::kMaximumPortableWorkspaceBundleBytes)) {
    *error = ControlResult::Error(
        "invalid_params", "file is not a portable workspace bundle");
    return false;
  }
  if (!base::ReadFileToStringWithMaxSize(
          path, bytes, session::kMaximumPortableWorkspaceBundleBytes)) {
    *error = ControlResult::Error("internal", "file could not be read");
    return false;
  }
  return true;
}

bool ParseAbsolutePath(const ControlParams& params,
                       base::FilePath* path,
                       ControlResult* error) {
  const std::string* text = params.FindString("path");
  if (!text || text->empty()) {
    *error = ControlResult::Error("invalid_params", "path is required");
    return false;
  }
  *path = base::FilePath::FromUTF8Unsafe(*text);
  if (!path->IsAbsolute()) {
    *error = ControlResult::Error("invalid_params", "path must be absolute");
    return false;
  }
  return true;
}

bool ParseWorkspaceUuid(const ControlParams& params,
                        base::Uuid* workspace_id,
                        ControlResult* error) {
  const std::string* text = params.FindString("workspaceId");
  if (!text || text->empty()) {
    *error = ControlResult::Error("invalid_params", "workspaceId is required");
    return false;
  }
  *workspace_id = base::Uuid::ParseLowercase(*text);
  if (!workspace_id->is_valid()) {
    *error = ControlResult::Error("invalid_params",
                                  "workspaceId must be a lowercase UUID");
    return false;
  }
  return true;
}

// Reads the durable tree and structure state the portable codec needs. Returns
// false with `error` set when either authority is unavailable or malformed.
bool ReadDurableTree(SessionBridge* bridge,
                     tab_tree::TabTreeSnapshot* tree,
                     session::WorkspaceStructureState* structure,
                     ControlResult* error) {
  if (!bridge->ExportTabTreeSnapshot(tree)) {
    *error = ControlResult::Error("internal", "tab tree snapshot failed");
    return false;
  }
  const std::optional<std::string> encoded =
      bridge->tab_tree_store()->ReadWorkspaceStructureState();
  if (!encoded) {
    *error =
        ControlResult::Error("internal", "workspace structure is unreadable");
    return false;
  }
  if (encoded->empty()) {
    return true;
  }
  std::optional<session::WorkspaceStructureState> decoded =
      session::DecodeWorkspaceStructureState(*encoded);
  if (!decoded) {
    *error =
        ControlResult::Error("internal", "workspace structure is malformed");
    return false;
  }
  *structure = std::move(*decoded);
  return true;
}

// File access may block, which the UI thread forbids (DCHECK in
// thread_restrictions.cc), so `work` runs on the pool and `reply` turns its
// answer into the control result back on the UI sequence.
template <typename T>
void RunBlockingThenContinue(
    base::OnceCallback<T()> work,
    base::OnceCallback<void(T, DeferredCompletion)> next,
    DeferredCompletion done) {
  // PostTaskAndReplyWithResult drops both callbacks when the pool has already
  // shut down, so the completion is shared and can still be answered below.
  auto completion = std::make_shared<DeferredCompletion>(std::move(done));
  const bool posted = base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      std::move(work),
      base::BindOnce(
          [](base::OnceCallback<void(T, DeferredCompletion)> next,
             std::shared_ptr<DeferredCompletion> completion, T value) {
            DeferredCompletion finish = std::move(*completion);
            if (finish) {
              std::move(next).Run(std::move(value), std::move(finish));
            }
          },
          std::move(next), completion));
  if (!posted) {
    DeferredCompletion abandoned = std::move(*completion);
    if (abandoned) {
      std::move(abandoned).Run(ControlResult::Error(
          "internal", "the browser is shutting down; the file was untouched"));
    }
  }
}

template <typename T>
void RunBlockingThenReply(base::OnceCallback<T()> work,
                          base::OnceCallback<ControlResult(T)> reply,
                          DeferredCompletion done) {
  RunBlockingThenContinue<T>(
      std::move(work),
      base::BindOnce(
          [](base::OnceCallback<ControlResult(T)> reply, T value,
             DeferredCompletion done) {
            std::move(done).Run(std::move(reply).Run(std::move(value)));
          },
          std::move(reply)),
      std::move(done));
}

struct PortableRead {
  std::string bytes;
  std::optional<ControlResult> error;
};

// The UI half of workspace.import, after the pool read the file. The answer
// comes from the commit, which runs later than this function returns.
void ImportPortableBytes(base::WeakPtr<Profile> profile,
                         PortableRead read,
                         DeferredCompletion done) {
  if (read.error) {
    std::move(done).Run(std::move(*read.error));
    return;
  }
  if (!profile) {
    std::move(done).Run(
        ControlResult::Error("internal", "profile is unavailable"));
    return;
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile.get());
  if (!bridge || !bridge->is_ready() || !bridge->tab_tree_store()) {
    std::move(done).Run(ControlResult::Error(
        "conflict", "workspace storage is not ready yet"));
    return;
  }
  std::optional<session::PortableWorkspaceStructure> imported =
      session::DecodePortableWorkspaceBundle(read.bytes);
  if (!imported) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "file is not a supported portable workspace bundle"));
    return;
  }
  ControlResult error;
  tab_tree::TabTreeSnapshot current_tree;
  session::WorkspaceStructureState current_structure;
  if (!ReadDurableTree(bridge, &current_tree, &current_structure, &error)) {
    std::move(done).Run(std::move(error));
    return;
  }
  const session::PortableImportDestination destination =
      session::AnalyzePortableWorkspaceDestination(*imported, current_tree,
                                                   current_structure);
  const PortableImportCounts counts = CountPortableImport(destination);
  if (counts.conflicts) {
    // The import plan refuses a file with any conflict as a whole.
    std::move(done).Run(ControlResult::Error(
        "conflict",
        "the file conflicts with the current tree, nothing was imported"));
    return;
  }
  if (counts.imported == 0) {
    // Nothing new and no conflict: the file is already present.
    std::move(done).Run(PortableImportOutcome(
        SessionBridge::PortableImportResult::kNoChanges, counts));
    return;
  }
  // The control surface already validated the request; the bridge replans
  // against the durable tree and owns the single write transaction.
  bridge->CommitPortableWorkspaceImport(
      *imported, base::BindRepeating([] { return true; }),
      base::BindOnce(
          [](PortableImportCounts counts, DeferredCompletion done,
             SessionBridge::PortableImportResult result) {
            std::move(done).Run(PortableImportOutcome(result, counts));
          },
          counts, std::move(done)));
}

}  // namespace

std::optional<ControlResult> WriteExportFile(
    const base::FilePath& download_directory,
    const base::FilePath& requested,
    const std::string& bytes) {
  // Only the name is the client's. The comparison is literal, so a symlink
  // anywhere in the requested directories fails it. Both spellings of the
  // folder itself are accepted, because a client reads it from `download.list`.
  const base::FilePath directory = requested.DirName();
  if (requested.ReferencesParent() ||
      (directory != download_directory &&
       directory != base::MakeAbsoluteFilePath(download_directory))) {
    return ControlResult::Error(
        "not_allowed", "workspace.export writes only into the download folder");
  }
  if (base::IsLink(requested)) {
    return ControlResult::Error("invalid_params",
                                "symlinked paths are not accepted");
  }
  // FLAG_CREATE is O_CREAT | O_EXCL: it neither replaces a file nor follows a
  // symlink that appeared after the check above.
  base::File file(requested, base::File::FLAG_CREATE | base::File::FLAG_WRITE);
  if (!file.IsValid()) {
    return file.error_details() == base::File::FILE_ERROR_EXISTS
               ? ControlResult::Error("conflict", "the file already exists")
               : ControlResult::Error("job_failed",
                                      "file could not be written");
  }
  if (!file.WriteAtCurrentPosAndCheck(base::as_byte_span(bytes))) {
    file.Close();
    base::DeleteFile(requested);
    return ControlResult::Error("job_failed", "file could not be written");
  }
  return std::nullopt;
}

ControlResult PortableImportOutcome(SessionBridge::PortableImportResult result,
                                    const PortableImportCounts& counts) {
  switch (result) {
    case SessionBridge::PortableImportResult::kImported:
    case SessionBridge::PortableImportResult::kNoChanges: {
      const bool imported =
          result == SessionBridge::PortableImportResult::kImported;
      base::DictValue value;
      value.Set("imported", imported ? counts.imported : 0);
      value.Set("skipped", imported ? counts.skipped
                                    : counts.imported + counts.skipped);
      return ControlResult::Success(std::move(value));
    }
    case SessionBridge::PortableImportResult::kConflict:
      return ControlResult::Error(
          "conflict", "the destination changed since the file was inspected");
    case SessionBridge::PortableImportResult::kUnavailable:
      return ControlResult::Error(
          "conflict", "workspace storage is busy or not ready");
    case SessionBridge::PortableImportResult::kFailed:
      return ControlResult::Error("job_failed",
                                  "the portable import transaction failed");
  }
  return ControlResult::Error("internal", "unhandled import result");
}

PortableImportCounts CountPortableImport(
    const session::PortableImportDestination& destination) {
  PortableImportCounts counts;
  for (const session::PortableWorkspaceDestination& workspace :
       destination.workspaces) {
    switch (workspace.kind) {
      case session::PortableDestinationKind::kNew:
        ++counts.imported;
        break;
      case session::PortableDestinationKind::kIdentical:
        ++counts.skipped;
        break;
      case session::PortableDestinationKind::kConflict:
        ++counts.skipped;
        counts.conflicts = true;
        break;
    }
  }
  counts.imported += static_cast<int>(destination.new_nodes +
                                      destination.new_splits +
                                      destination.new_archives);
  counts.skipped += static_cast<int>(
      destination.identical_nodes + destination.conflicting_nodes +
      destination.identical_splits + destination.conflicting_splits +
      destination.identical_archives + destination.conflicting_archives);
  counts.conflicts |= destination.conflicting_nodes != 0 ||
                      destination.conflicting_splits != 0 ||
                      destination.conflicting_archives != 0;
  return counts;
}

ControlResult ListSessions(Profile* profile, const ControlParams& params) {
  if (!profile) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  const std::string* requested_window = params.FindString("windowId");
  ProfileBrowserCollection* browsers =
      ProfileBrowserCollection::GetForProfile(profile);
  if (!browsers) {
    return ControlResult::Error("internal",
                                "browser collection is unavailable");
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  base::ListValue sessions;
  browsers->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (!browser ||
            browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            browser->IsDeleteScheduled()) {
          return true;
        }
        const std::string window_id = WindowIdFor(browser, bridge);
        if (requested_window && *requested_window != window_id) {
          return true;
        }
        TabStripModel* tabs = browser->GetTabStripModel();
        if (!tabs) {
          return true;
        }
        base::DictValue entry;
        entry.Set("id", window_id);
        entry.Set("windowId", window_id);
        entry.Set("tabCount", tabs->count());
        if (content::WebContents* active = tabs->GetActiveWebContents()) {
          entry.Set("name", base::UTF16ToUTF8(active->GetTitle()));
        }
        if (bridge) {
          const std::optional<session::WindowSessionMetadata> metadata =
              bridge->GetWindowSessionMetadata(browser);
          if (metadata && metadata->active_workspace_id.is_valid()) {
            entry.Set("workspaceId",
                      metadata->active_workspace_id.AsLowercaseString());
          }
        }
        sessions.Append(std::move(entry));
        return true;
      },
      BrowserCollection::Order::kActivation);
  base::DictValue result;
  result.Set("sessions", std::move(sessions));
  return ControlResult::Success(std::move(result));
}

ControlResult RestoreSession(Profile* profile, const ControlParams& params) {
  const std::string* session_id = params.FindString("sessionId");
  if (!session_id || session_id->empty()) {
    return ControlResult::Error("invalid_params", "sessionId is required");
  }
  return ControlResult::Error(
      "unsupported",
      "Ahoi stores no named sessions; Chromium's SessionService only restores "
      "the implicit last session");
}

ControlResult SaveSession(Profile* profile, const ControlParams& params) {
  if (const base::Value* window_id = params.Find("windowId");
      window_id && !window_id->is_string()) {
    return ControlResult::Error("invalid_params", "windowId must be a string");
  }
  if (const std::string* name = params.FindString("name");
      name && name->size() > 120) {
    return ControlResult::Error("invalid_params",
                                "name is limited to 120 bytes");
  }
  return ControlResult::Error(
      "unsupported",
      "Ahoi stores no named sessions; there is no session snapshot store to "
      "write");
}

void ExportWorkspace(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done) {
  base::Uuid workspace_id;
  ControlResult error;
  if (!ParseWorkspaceUuid(params, &workspace_id, &error)) {
    std::move(done).Run(std::move(error));
    return;
  }
  base::FilePath path;
  if (!ParseAbsolutePath(params, &path, &error)) {
    std::move(done).Run(std::move(error));
    return;
  }
  if (!profile) {
    std::move(done).Run(
        ControlResult::Error("internal", "profile is unavailable"));
    return;
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  if (!bridge || !bridge->is_ready() || !bridge->tab_tree_store()) {
    std::move(done).Run(ControlResult::Error(
        "conflict", "workspace storage is not ready yet"));
    return;
  }
  tab_tree::TabTreeSnapshot snapshot;
  session::WorkspaceStructureState structure;
  if (!ReadDurableTree(bridge, &snapshot, &structure, &error)) {
    std::move(done).Run(std::move(error));
    return;
  }
  const std::optional<session::PortableWorkspaceStructure> chosen =
      session::SelectPortableWorkspaceStructure(
          snapshot, structure, {workspace_id},
          /*include_temporary_pages=*/false, /*include_archives=*/true);
  if (!chosen) {
    std::move(done).Run(ControlResult::Error(
        "not_found",
        "workspace does not exist or has no portable structure"));
    return;
  }
  std::optional<std::string> bytes =
      session::EncodePortableWorkspaceBundle(*chosen);
  if (!bytes) {
    std::move(done).Run(
        ControlResult::Error("internal", "workspace could not be encoded"));
    return;
  }
  const int records = static_cast<int>(
      chosen->tree.workspaces.size() + chosen->tree.nodes.size() +
      chosen->splits.size() + chosen->archives.size());
  std::string digest = base::HexEncodeLower(crypto::hash::Sha256(*bytes));
  std::u16string path_text = path.LossyDisplayName();
  RunBlockingThenReply<std::optional<ControlResult>>(
      base::BindOnce(&WriteExportFile,
                     DownloadPrefs::FromBrowserContext(profile)->DownloadPath(),
                     std::move(path), std::move(*bytes)),
      base::BindOnce(
          [](std::u16string path_text, std::string digest, int records,
             std::optional<ControlResult> error) {
            if (error) {
              return std::move(*error);
            }
            base::DictValue result;
            result.Set("path", std::move(path_text));
            result.Set("sha256", std::move(digest));
            result.Set("records", records);
            return ControlResult::Success(std::move(result));
          },
          std::move(path_text), std::move(digest), records),
      std::move(done));
}

void ImportWorkspace(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done) {
  base::FilePath path;
  ControlResult error;
  if (!ParseAbsolutePath(params, &path, &error)) {
    std::move(done).Run(std::move(error));
    return;
  }
  const std::string* mode = params.FindString("mode");
  if (!mode || (*mode != "merge" && *mode != "replace")) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "mode must be merge or replace"));
    return;
  }
  if (*mode == "replace") {
    std::move(done).Run(ControlResult::Error(
        "unsupported",
        "the portable import never replaces existing workspaces; use merge"));
    return;
  }
  if (!profile) {
    std::move(done).Run(
        ControlResult::Error("internal", "profile is unavailable"));
    return;
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  if (!bridge || !bridge->is_ready() || !bridge->tab_tree_store()) {
    std::move(done).Run(ControlResult::Error(
        "conflict", "workspace storage is not ready yet"));
    return;
  }
  RunBlockingThenContinue<PortableRead>(
      base::BindOnce(
          [](base::FilePath path) {
            PortableRead read;
            ControlResult read_error;
            if (!ReadPortableFile(path, &read.bytes, &read_error)) {
              read.error = std::move(read_error);
            }
            return read;
          },
          std::move(path)),
      base::BindOnce(&ImportPortableBytes, profile->GetWeakPtr()),
      std::move(done));
}

ControlResult SyncStatus(Profile* profile, const ControlParams& params) {
  if (!profile) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  sync::ProfileSyncService* service =
      sync::ProfileSyncServiceFactory::GetForProfile(profile);
  const bool enabled = service && service->sync_enabled();
  const sync::SyncTransportStatus status =
      service ? service->transport_status() : sync::SyncTransportStatus();
  std::string_view state = "idle";
  if (!enabled) {
    state = "disabled";
  } else if (!status.local_store_issue.empty() ||
             !status.key_setup_issue.empty() ||
             !status.retry.last_error.empty()) {
    // ProfileSyncService exposes no in-flight flag, so a running sync stays
    // `idle` until it either completes or records an error.
    state = "error";
  }
  base::DictValue result;
  result.Set("enabled", enabled);
  result.Set("state", state);
  // ProfileSyncService keeps no completion timestamp, so this stays null instead
  // of inventing one.
  result.Set("lastSyncAt", base::Value());
  result.Set("pendingChanges", status.pending_outbox);
  return ControlResult::Success(std::move(result));
}

ControlResult TriggerSync(Profile* profile, const ControlParams& params) {
  if (!profile) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  sync::ProfileSyncService* service =
      sync::ProfileSyncServiceFactory::GetForProfile(profile);
  if (!service || !service->initialized()) {
    return ControlResult::Error("conflict", "sync service is not available");
  }
  if (!service->sync_enabled()) {
    return ControlResult::Error("conflict", "sync is disabled");
  }
  service->SyncNowFromUser();
  base::DictValue result;
  result.Set("ok", true);
  result.Set("startedAt", base::TimeFormatAsIso8601(base::Time::Now()));
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control::session_actions
