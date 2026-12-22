// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_SYNC_PUMP_H_
#define AHOI_BROWSER_SYNC_SYNC_PUMP_H_

#include <cstddef>
#include <string>
#include <vector>

#include "ahoi/browser/sync/bookmark_sync_bridge_types.h"
#include "ahoi/browser/sync/sync_authorization.h"
#include "ahoi/browser/sync/sync_model.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

namespace ahoi::sync {

class SyncProvider;
class SyncStore;

// Sequence-affine transport state machine between the local-first SyncStore
// and one asynchronous provider. The store remains canonical: uploads are
// acknowledged by mutation id, downloads commit atomically with their token,
// and a provider failure can never discard an outbox row.
class SyncPump final {
 public:
  struct Options {
    size_t upload_batch_size = 100;
    base::TimeDelta initial_retry_delay = base::Seconds(5);
    base::TimeDelta maximum_retry_delay = base::Hours(1);
    // Being offline, asleep or briefly fenced ends without a notification, so
    // a long backoff would keep a Mac apart well after its network returned.
    base::TimeDelta maximum_transient_retry_delay = base::Minutes(1);
    // A provider call that never answers must not hold the pump forever.
    base::TimeDelta provider_call_timeout = base::Minutes(5);
    bool bookmark_sync_enabled = false;
    // A "merge_required" upload first imports the staged server version and
    // resends within the same cycle; only then does a short retry follow.
    int maximum_merge_rounds = 2;
    base::TimeDelta merge_retry_delay = base::Seconds(5);
    base::TimeDelta maximum_merge_retry_delay = base::Minutes(5);
  };

  using CompletionCallback =
      base::OnceCallback<void(bool success, std::string safe_error)>;

  SyncPump(SyncStore* store, SyncProvider* provider);
  SyncPump(SyncStore* store, SyncProvider* provider, Options options);
  SyncPump(const SyncPump&) = delete;
  SyncPump& operator=(const SyncPump&) = delete;
  ~SyncPump();

  // Coalesces a request received during an active cycle and runs it before
  // completing callers. Returns false only when this object cannot start.
  // A user request bypasses only the local retry deadline for this attempt;
  // provider authorization and server/SDK retry limits remain authoritative.
  bool SyncNow(CompletionCallback callback, bool user_initiated = false);
  void SetIncomingAppliedCallback(
      base::RepeatingCallback<void(SyncAuthorization)> callback);
  void Cancel();
  // Separate local approval, default off. A transition cancels old cycle
  // callbacks without acknowledging or removing queued records.
  void SetBookmarkSyncEnabled(bool enabled);

  bool syncing_for_testing() const { return syncing_; }

 private:
  void BindIncomingCallback();
  void OnIncomingAvailable(SyncAuthorization authorization);
  void StartPendingReceive();
  void FinishReceive(bool success);
  void StartCycle(bool user_initiated = false);
  void StartCallTimeout();
  void OnCallTimeout();
  void UploadNextPage();
  void OnUploadFinished(std::vector<SyncChange> attempted,
                        SyncAuthorization transport_authorization,
                        BookmarkSyncAuthorization authorization,
                        bool success,
                        std::vector<std::string> acknowledged_ids,
                        std::string error);
  void DownloadNextPage(std::string requested_token);
  void OnDownloadFinished(std::string requested_token,
                          SyncAuthorization transport_authorization,
                          BookmarkSyncAuthorization authorization,
                          bool success,
                          ProviderBatch batch,
                          std::string error);
  void FinishSuccess();
  void FinishFailure(std::string error);
  base::TimeDelta NextRetryDelay(const std::string& error) const;
  void OnMergeRetryDue();
  void RunCallbacks(bool success, const std::string& safe_error);

  const raw_ptr<SyncStore> store_;
  const raw_ptr<SyncProvider> provider_;
  const Options options_;
  const scoped_refptr<base::SequencedTaskRunner> task_runner_;
  std::vector<CompletionCallback> callbacks_;
  bool syncing_ = false;
  bool cycle_requested_ = false;
  bool bookmark_sync_enabled_ = false;
  bool receive_only_ = false;
  bool received_changes_ = false;
  bool queued_user_sync_ = false;
  // The upload failure to report once this cycle has still downloaded.
  std::string upload_error_;
  base::OneShotTimer call_timeout_;
  // Resend rounds in this cycle, and merge failures since the last success.
  int merge_rounds_ = 0;
  int merge_failures_ = 0;
  SyncAuthorization receive_authorization_;
  SyncAuthorization pending_receive_authorization_;
  base::RepeatingCallback<void(SyncAuthorization)> incoming_applied_callback_;
  base::WeakPtrFactory<SyncPump> weak_ptr_factory_{this};
};

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_SYNC_PUMP_H_
