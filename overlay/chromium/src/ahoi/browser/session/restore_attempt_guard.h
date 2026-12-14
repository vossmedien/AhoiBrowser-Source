// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_RESTORE_ATTEMPT_GUARD_H_
#define AHOI_BROWSER_SESSION_RESTORE_ATTEMPT_GUARD_H_

#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

class PrefService;

namespace ahoi::session {

// How long the reopened session has to stay up before the start counts as
// successful. SessionRestore reports "restored" once the tabs exist, before
// their pages have loaded; a page that ends the browser does so afterwards.
inline constexpr base::TimeDelta kRestoreSettleDelay = base::Seconds(30);

// Detects a start that ended while the last session was being reopened.
//
// Chromium marks a running session as "Crashed" in the profile preferences,
// but writes that mark with the normal delayed preference commit. A process
// that ends within the first seconds leaves "Normal" on disk, and the next
// start with "continue where I left off" would reopen the same pages unasked.
//
// This guard writes its own mark and waits until it is on disk before the
// reopening starts. The mark is removed once the reopened session has stayed
// up for `kRestoreSettleDelay`, or at an orderly shutdown. A mark found at
// construction therefore means the previous attempt was interrupted; startup
// then asks instead of reopening (`StartupPolicyContext`).
//
// One instance per regular Profile, on the UI sequence.
class RestoreAttemptGuard {
 public:
  // `prefs` may be null; the guard then reports nothing and delays nothing.
  explicit RestoreAttemptGuard(PrefService* prefs);
  RestoreAttemptGuard(const RestoreAttemptGuard&) = delete;
  RestoreAttemptGuard& operator=(const RestoreAttemptGuard&) = delete;
  ~RestoreAttemptGuard();

  // True until this process starts an attempt of its own or the user declines
  // the interrupted session.
  bool previous_attempt_interrupted() const {
    return previous_attempt_interrupted_;
  }

  // Sets the mark, commits it and runs `start_restore` once it is on disk.
  // `start_restore` is dropped if the guard is destroyed or shut down first.
  void BeginAttempt(base::OnceClosure start_restore);

  // SessionRestore created the tabs of this Profile. Starts the settle delay
  // of a running attempt; ignored otherwise (reopening a closed tab or window
  // reports the same event).
  void OnRestoreFinished();

  // The user chose to start without the tabs of the interrupted session.
  void DeclineInterruptedSession();

  // The Profile shuts down in order: the process did not end by itself.
  void OnOrderlyShutdown();

 private:
  enum class Attempt {
    kNone,
    // The mark is set and being committed.
    kCommitting,
    // The reopening runs.
    kRestoring,
    // The tabs exist; the settle delay runs.
    kSettling,
  };

  void OnMarkDurable();
  void ClearMark();

  raw_ptr<PrefService> prefs_;
  bool previous_attempt_interrupted_ = false;
  Attempt attempt_ = Attempt::kNone;
  std::vector<base::OnceClosure> pending_starts_;
  base::OneShotTimer settle_timer_;
  base::WeakPtrFactory<RestoreAttemptGuard> weak_factory_{this};
};

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_RESTORE_ATTEMPT_GUARD_H_
