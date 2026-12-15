// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/sync_status_presentation.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

using Reason = SyncStatusReason;

SyncTransportStatus Ready() {
  return {.enabled = true, .provider_available = true};
}

TEST(SyncStatusPresentationTest, OffOnlyWhenTheOptInIsOff) {
  EXPECT_EQ((SyncStatusPresentation{.reason = Reason::kOff}),
            DescribeSyncStatus({}, /*cloudkit_configured=*/true));
  // An enabled opt-in whose store is not open yet is never reported as off.
  SyncTransportStatus opening{.enabled = true,
                              .local_store_issue = "store_opening"};
  EXPECT_EQ(Reason::kStoreOpening, DescribeSyncStatus(opening, true).reason);
  EXPECT_FALSE(DescribeSyncStatus(opening, true).can_sync_now);
}

TEST(SyncStatusPresentationTest, IncompatibleStoreOffersOnlyRetention) {
  SyncTransportStatus status{.enabled = true,
                             .provider_available = true,
                             .local_store_issue = "store_incompatible"};
  const SyncStatusPresentation presentation = DescribeSyncStatus(status, true);
  EXPECT_EQ(Reason::kStoreIncompatible, presentation.reason);
  EXPECT_TRUE(presentation.can_retain_local_store);
  EXPECT_FALSE(presentation.can_sync_now);
  EXPECT_FALSE(presentation.can_retry_key);

  // Bytes from a newer build are never offered for retention (downgrade).
  status.local_store_issue = "store_newer";
  EXPECT_EQ((SyncStatusPresentation{.reason = Reason::kStoreNewer}),
            DescribeSyncStatus(status, true));

  status.local_store_issue = "store_unavailable";
  EXPECT_EQ((SyncStatusPresentation{.reason = Reason::kStoreUnavailable}),
            DescribeSyncStatus(status, true));
}

TEST(SyncStatusPresentationTest, MissingBundleConfigurationIsNamed) {
  const SyncTransportStatus local{.enabled = true};
  EXPECT_EQ(Reason::kCloudKitNotConfigured,
            DescribeSyncStatus(local, /*cloudkit_configured=*/false).reason);
  EXPECT_EQ(Reason::kCloudKitUnavailable,
            DescribeSyncStatus(local, /*cloudkit_configured=*/true).reason);
  EXPECT_FALSE(DescribeSyncStatus(local, true).can_sync_now);
}

TEST(SyncStatusPresentationTest, ICloudAccountAndKeyStatesAreConcrete) {
  SyncTransportStatus status{.enabled = true,
                             .key_setup_issue = "key_setup_account_unavailable"};
  SyncStatusPresentation presentation = DescribeSyncStatus(status, true);
  EXPECT_EQ(Reason::kICloudAccountUnavailable, presentation.reason);
  EXPECT_TRUE(presentation.can_retry_key);
  EXPECT_FALSE(presentation.can_sync_now);

  status.key_setup_issue = "key_setup_waiting_for_key";
  EXPECT_EQ(Reason::kWaitingForKey, DescribeSyncStatus(status, true).reason);
  status.key_setup_issue = "key_setup_busy";
  EXPECT_EQ(Reason::kKeySetupInProgress,
            DescribeSyncStatus(status, true).reason);
  status.key_setup_issue = "key_setup_timed_out";
  EXPECT_EQ(Reason::kKeySetupInterrupted,
            DescribeSyncStatus(status, true).reason);
}

TEST(SyncStatusPresentationTest, RecoveryBlocksManualSyncAndKeyRetry) {
  SyncTransportStatus status = Ready();
  status.account_transition_pending = true;
  status.key_setup_issue = "key_setup_account_changed";
  SyncStatusPresentation presentation = DescribeSyncStatus(status, true);
  EXPECT_EQ(Reason::kAccountTransition, presentation.reason);
  EXPECT_FALSE(presentation.can_sync_now);
  EXPECT_FALSE(presentation.can_retry_key);

  status = Ready();
  status.zone_recovery_pending = true;
  presentation = DescribeSyncStatus(status, true);
  EXPECT_EQ(Reason::kZoneRecovery, presentation.reason);
  EXPECT_FALSE(presentation.can_sync_now);
}

TEST(SyncStatusPresentationTest, ReadyTransportAllowsManualSync) {
  SyncTransportStatus status = Ready();
  EXPECT_EQ((SyncStatusPresentation{.reason = Reason::kReady,
                                    .can_sync_now = true}),
            DescribeSyncStatus(status, true));
  status.pending_outbox = 3;
  EXPECT_EQ(Reason::kChangesPending, DescribeSyncStatus(status, true).reason);
  EXPECT_TRUE(DescribeSyncStatus(status, true).can_sync_now);
  status.retry.attempt = 1;
  EXPECT_EQ(Reason::kRetryScheduled, DescribeSyncStatus(status, true).reason);
  EXPECT_TRUE(DescribeSyncStatus(status, true).can_sync_now);
}

// #131: a rejected tab-tree projection sets kStoreError while the transport
// itself is ready; Settings must not say "ready" then, and sync-now stays
// available as the retry.
TEST(SyncStatusPresentationTest, SharedTabStoreErrorIsNotReady) {
  SyncTransportStatus status = Ready();
  EXPECT_EQ((SyncStatusPresentation{.reason = Reason::kSharedTabsStoreError,
                                    .can_sync_now = true}),
            DescribeSyncStatus(status, true, SharedTabSyncIssue::kStoreError));
  // It also outranks pending changes and a scheduled retry, which would
  // otherwise suggest the tabs are merely waiting.
  status.pending_outbox = 2;
  status.retry.attempt = 1;
  EXPECT_EQ(Reason::kSharedTabsStoreError,
            DescribeSyncStatus(status, true, SharedTabSyncIssue::kStoreError)
                .reason);

  // Other shared-tab issues are transient and keep the transport reason.
  status = Ready();
  for (SharedTabSyncIssue issue :
       {SharedTabSyncIssue::kNone, SharedTabSyncIssue::kCaptureDeferred,
        SharedTabSyncIssue::kBootstrapPending,
        SharedTabSyncIssue::kNativeNotReady}) {
    EXPECT_EQ(Reason::kReady, DescribeSyncStatus(status, true, issue).reason);
  }

  // A missing prerequisite still wins over the tab-tree error.
  status.provider_available = false;
  EXPECT_EQ(Reason::kCloudKitUnavailable,
            DescribeSyncStatus(status, true, SharedTabSyncIssue::kStoreError)
                .reason);
  EXPECT_EQ(Reason::kOff, DescribeSyncStatus({}, true,
                                             SharedTabSyncIssue::kStoreError)
                              .reason);
}

}  // namespace
}  // namespace ahoi::sync
