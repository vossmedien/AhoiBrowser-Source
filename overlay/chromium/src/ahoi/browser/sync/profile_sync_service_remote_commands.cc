// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/profile_sync_service.h"

#include <utility>
#include <vector>

#include "ahoi/browser/sync/profile_sync_ui_bridge.h"
#include "ahoi/browser/sync/remote_command_security.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "url/gurl.h"

namespace ahoi::sync {

void ProfileSyncService::OnRemoteCommandsClaimed(
    std::vector<RemoteCommandRecord> commands) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null()) {
    return;
  }
  for (const RemoteCommandRecord& command : commands) {
    // ClaimRemoteCommands() runs on the blocking backend sequence with a
    // by-value policy snapshot. Re-read and cryptographically validate the
    // current UI-sequence authority immediately before dispatch so a disable,
    // transport/recovery transition, or sender-key revoke/rotation that occurs
    // while the claim is in flight always wins. The backend remains the sole
    // owner of queued -> delivered and replay-consumption semantics.
    const RemoteCommandValidationFailure authorization =
        RevalidateDeliveredRemoteCommandForExecution(
            command, local_device_id_, CurrentRemoteCommandPolicy(),
            base::Time::Now());
    if (authorization != RemoteCommandValidationFailure::kNone) {
      CompleteRemoteCommand(command, false,
                            SafeRemoteCommandFailureCode(authorization));
      continue;
    }
    bool executed = false;
    if (ui_bridge_) {
      switch (command.kind) {
        case RemoteCommandKind::kOpen:
          executed = ui_bridge_->OpenNormalTabFromRemoteCommand(
              GURL(command.url), command.workspace_id);
          break;
        case RemoteCommandKind::kDownload: {
          const GURL url(command.url);
          if (!IsRemoteDownloadDestinationAllowed(url)) {
            CompleteRemoteCommand(command, false, "invalid_command");
            continue;
          }
          auto still_authorized = base::BindRepeating(
              [](base::WeakPtr<ProfileSyncService> service,
                 const RemoteCommandRecord& pending) {
                return service && !service->shutting_down_ &&
                       service->sync_enabled_ && !service->backend_.is_null() &&
                       RevalidateDeliveredRemoteCommandForExecution(
                           pending, service->local_device_id_,
                           service->CurrentRemoteCommandPolicy(),
                           base::Time::Now()) ==
                           RemoteCommandValidationFailure::kNone;
              },
              backend_weak_ptr_factory_.GetWeakPtr(), command);
          ui_bridge_->ConfirmRemoteDownloadFromCommand(
              url, std::move(still_authorized),
              base::BindOnce(&ProfileSyncService::OnRemoteDownloadConfirmed,
                             backend_weak_ptr_factory_.GetWeakPtr(), command));
          continue;
        }
        case RemoteCommandKind::kFocus:
        case RemoteCommandKind::kClose: {
          const auto key =
              command.tab_id ? local_tab_keys_by_sync_id_.find(*command.tab_id)
                             : local_tab_keys_by_sync_id_.end();
          if (key != local_tab_keys_by_sync_id_.end()) {
            executed =
                command.kind == RemoteCommandKind::kFocus
                    ? ui_bridge_->FocusNormalTabFromRemoteCommand(key->second)
                    : ui_bridge_->CloseNormalTabFromRemoteCommand(key->second);
          }
          break;
        }
      }
    }
    CompleteRemoteCommand(command, executed,
                          executed ? "executed" : "not_found");
  }
  if (!commands.empty()) {
    SyncNow();
  }
}

void ProfileSyncService::OnRemoteDownloadConfirmed(
    RemoteCommandRecord command,
    bool started) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null()) {
    return;
  }
  const auto authorization = RevalidateDeliveredRemoteCommandForExecution(
      command, local_device_id_, CurrentRemoteCommandPolicy(),
      base::Time::Now());
  const bool executed =
      started && authorization == RemoteCommandValidationFailure::kNone;
  CompleteRemoteCommand(command, executed,
                        executed ? "download_started" : "download_rejected");
  SyncNow();
}

}  // namespace ahoi::sync
