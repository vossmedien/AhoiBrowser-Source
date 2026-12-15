// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_
#define AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_

#include "ahoi/browser/sync/shared_tab_sync_types.h"
#include "ahoi/browser/sync/sync_model.h"

namespace ahoi::sync {

// The one reason Settings shows for the current sync state. Ordered by
// precedence: the first missing prerequisite wins.
enum class SyncStatusReason {
  kOff,
  kStoreOpening,
  kStoreIncompatible,
  kStoreNewer,
  kStoreUnavailable,
  kCloudKitNotConfigured,
  kAccountTransition,
  kZoneRecovery,
  kICloudAccountUnavailable,
  kWaitingForKey,
  kKeySetupInProgress,
  kKeySetupInterrupted,
  kCloudKitUnavailable,
  // The shared tab tree could not be stored or projected (#131), so this
  // Mac's tabs do not reach other devices although the transport is ready.
  kSharedTabsStoreError,
  kRetryScheduled,
  kChangesPending,
  kReady,
};

struct SyncStatusPresentation {
  SyncStatusReason reason = SyncStatusReason::kOff;
  bool can_sync_now = false;
  bool can_retry_key = false;
  bool can_retain_local_store = false;

  friend bool operator==(const SyncStatusPresentation&,
                         const SyncStatusPresentation&) = default;
};

// `cloudkit_configured` is whether the signed bundle carries the CloudKit
// runtime configuration; reading it never creates a provider.
// `shared_tab_issue` is the service's current shared tab-tree issue; only
// `kStoreError` changes the reason, so the transport alone never claims
// "ready" while tabs fail to sync.
SyncStatusPresentation DescribeSyncStatus(
    const SyncTransportStatus& status,
    bool cloudkit_configured,
    SharedTabSyncIssue shared_tab_issue = SharedTabSyncIssue::kNone);

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_
