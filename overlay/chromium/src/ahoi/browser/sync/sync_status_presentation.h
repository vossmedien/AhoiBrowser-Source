// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_
#define AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_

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
SyncStatusPresentation DescribeSyncStatus(const SyncTransportStatus& status,
                                          bool cloudkit_configured);

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_SYNC_STATUS_PRESENTATION_H_
