// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_SESSION_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_SESSION_ACTIONS_H_

#include <optional>
#include <string>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/files/file_path.h"

class Profile;

namespace ahoi::session {
struct PortableImportDestination;
}  // namespace ahoi::session

namespace ahoi::control::session_actions {

// WP-11 of docs/design/2026-10-29-mcp-control-surface.md: sessions, portable
// workspace export/import and sync as UI-free free functions.
//
// Everything here calls the existing product services — SessionBridge for the
// window/tree join, the portable workspace codec for files and
// ProfileSyncService for sync state — and never keeps a second copy of that
// state.
//
// `session.list` reports the live windows of the profile, because Ahoi has no
// named session store: Chromium's SessionService restores one implicit last
// session, not user-named snapshots. `session.save` and `session.restore`
// therefore answer `unsupported` until the product grows such a store.
//
// Revision and scope are server state (AC-06, AC-11) and never appear here.

// `session.list {windowId?}` -> `{sessions:[{id, windowId, name?,
// workspaceId?, tabCount}]}` in activation order. Ids are the same window
// identity `window.list` publishes.
ControlResult ListSessions(Profile* profile, const ControlParams& params);

// `session.restore {sessionId}` -> `unsupported`.
ControlResult RestoreSession(Profile* profile, const ControlParams& params);

// `session.save {windowId?, name?}` -> `unsupported`.
ControlResult SaveSession(Profile* profile, const ControlParams& params);

// `workspace.export {workspaceId, path}` -> `{path, sha256, records}`.
// Encodes exactly the portable structure the settings export writes and reports
// its SHA-256. A client chooses the path, so the file may only be a new one
// directly in the profile's download folder (see WriteExportFile). The write
// runs on the thread pool because the UI thread must not block; `done` answers
// on the UI sequence.
void ExportWorkspace(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done);

// Writes `bytes` to `requested` and answers nullopt, or the error to report:
// `not_allowed` outside `download_directory`, where only its direct children
// count; `invalid_params` for a symlink; `conflict` when the name exists, whose
// file stays untouched. The directory is the user's own setting, so a symlink
// there counts as that folder. Blocking; call on the thread pool.
std::optional<ControlResult> WriteExportFile(
    const base::FilePath& download_directory,
    const base::FilePath& requested,
    const std::string& bytes);

// What a portable file adds to this profile. A workspace is a record of its
// own: one without saved pages is still new, and only an all-empty count may
// report the file as already present.
struct PortableImportCounts {
  int imported = 0;
  int skipped = 0;
  bool conflicts = false;
};
PortableImportCounts CountPortableImport(
    const session::PortableImportDestination& destination);

// What the commit of a planned import answers: the counts when it wrote or found
// nothing to write, an error otherwise.
ControlResult PortableImportOutcome(SessionBridge::PortableImportResult result,
                                    const PortableImportCounts& counts);

// `workspace.import {path, mode}` -> `{imported, skipped}`.
//
// The commit runs through SessionBridge::CommitPortableWorkspaceImport(), which
// replans against the durable tree and persists in one transaction; `done` runs
// with its outcome, so a success means the workspaces are stored.
// `mode:"replace"` is `unsupported` because the product never replaces existing
// workspaces. The file is read on the thread pool; decoding and the commit run
// back on the UI sequence.
void ImportWorkspace(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done);

// `sync.status` -> `{enabled, state, lastSyncAt, pendingChanges}`. Reads
// ProfileSyncService::transport_status() directly, not a cache. Two limits are
// reported honestly: ProfileSyncService exposes no in-flight flag, so `state`
// never becomes `syncing`, and it keeps no completion timestamp, so
// `lastSyncAt` stays null.
ControlResult SyncStatus(Profile* profile, const ControlParams& params);

// `sync.trigger` -> `{ok, startedAt}`. Starts a user-initiated run; a disabled or
// unavailable service answers `conflict`.
ControlResult TriggerSync(Profile* profile, const ControlParams& params);

}  // namespace ahoi::control::session_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_SESSION_ACTIONS_H_
