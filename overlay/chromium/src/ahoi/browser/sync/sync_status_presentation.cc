// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/sync_status_presentation.h"

namespace ahoi::sync {
namespace {

SyncStatusReason Reason(const SyncTransportStatus& status,
                        bool cloudkit_configured,
                        SharedTabSyncIssue shared_tab_issue) {
  if (!status.enabled) {
    return SyncStatusReason::kOff;
  }
  if (status.local_store_issue == "store_opening") {
    return SyncStatusReason::kStoreOpening;
  }
  if (status.local_store_issue == "store_incompatible") {
    return SyncStatusReason::kStoreIncompatible;
  }
  if (status.local_store_issue == "store_newer") {
    return SyncStatusReason::kStoreNewer;
  }
  if (!status.local_store_issue.empty()) {
    return SyncStatusReason::kStoreUnavailable;
  }
  if (!cloudkit_configured && !status.provider_available) {
    return SyncStatusReason::kCloudKitNotConfigured;
  }
  if (status.account_transition_pending) {
    return SyncStatusReason::kAccountTransition;
  }
  if (status.zone_recovery_pending) {
    return SyncStatusReason::kZoneRecovery;
  }
  if (status.key_setup_issue == "key_setup_account_unavailable") {
    return SyncStatusReason::kICloudAccountUnavailable;
  }
  if (status.key_setup_issue == "key_setup_waiting_for_key") {
    return SyncStatusReason::kWaitingForKey;
  }
  if (status.key_setup_issue == "key_setup_in_progress" ||
      status.key_setup_issue == "key_setup_busy") {
    return SyncStatusReason::kKeySetupInProgress;
  }
  if (!status.key_setup_issue.empty()) {
    return SyncStatusReason::kKeySetupInterrupted;
  }
  if (!status.provider_available) {
    return SyncStatusReason::kCloudKitUnavailable;
  }
  if (shared_tab_issue == SharedTabSyncIssue::kStoreError) {
    return SyncStatusReason::kSharedTabsStoreError;
  }
  if (status.retry.attempt > 0) {
    return SyncStatusReason::kRetryScheduled;
  }
  if (status.pending_outbox > 0) {
    return SyncStatusReason::kChangesPending;
  }
  return SyncStatusReason::kReady;
}

}  // namespace

SyncStatusPresentation DescribeSyncStatus(const SyncTransportStatus& status,
                                          bool cloudkit_configured,
                                          SharedTabSyncIssue shared_tab_issue) {
  const SyncStatusReason reason =
      Reason(status, cloudkit_configured, shared_tab_issue);
  const bool store_open = status.enabled && status.local_store_issue.empty();
  const bool recovery_pending =
      status.account_transition_pending || status.zone_recovery_pending;
  return {
      .reason = reason,
      .can_sync_now = store_open && status.provider_available &&
                      status.key_setup_issue.empty() && !recovery_pending,
      .can_retry_key = store_open && !status.key_setup_issue.empty() &&
                       !recovery_pending,
      .can_retain_local_store =
          reason == SyncStatusReason::kStoreIncompatible,
  };
}

}  // namespace ahoi::sync
