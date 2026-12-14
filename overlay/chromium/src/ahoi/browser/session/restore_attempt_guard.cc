// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/restore_attempt_guard.h"

#include <utility>

#include "ahoi/browser/session/session_prefs.h"
#include "base/functional/bind.h"
#include "components/prefs/pref_service.h"

namespace ahoi::session {

RestoreAttemptGuard::RestoreAttemptGuard(PrefService* prefs)
    : prefs_(prefs),
      previous_attempt_interrupted_(
          prefs && prefs->FindPreference(kRestoreAttemptPendingPref) &&
          prefs->GetBoolean(kRestoreAttemptPendingPref)) {}

RestoreAttemptGuard::~RestoreAttemptGuard() = default;

void RestoreAttemptGuard::BeginAttempt(base::OnceClosure start_restore) {
  if (!prefs_) {
    std::move(start_restore).Run();
    return;
  }
  previous_attempt_interrupted_ = false;
  if (attempt_ == Attempt::kRestoring) {
    // The mark of the running attempt is already on disk.
    std::move(start_restore).Run();
    return;
  }
  pending_starts_.push_back(std::move(start_restore));
  if (attempt_ == Attempt::kCommitting) {
    return;
  }
  settle_timer_.Stop();
  attempt_ = Attempt::kCommitting;
  prefs_->SetBoolean(kRestoreAttemptPendingPref, true);
  prefs_->CommitPendingWrite(base::BindOnce(
      &RestoreAttemptGuard::OnMarkDurable, weak_factory_.GetWeakPtr()));
}

void RestoreAttemptGuard::OnRestoreFinished() {
  if (attempt_ != Attempt::kRestoring) {
    return;
  }
  attempt_ = Attempt::kSettling;
  settle_timer_.Start(FROM_HERE, kRestoreSettleDelay,
                      base::BindOnce(&RestoreAttemptGuard::ClearMark,
                                     base::Unretained(this)));
}

void RestoreAttemptGuard::DeclineInterruptedSession() {
  previous_attempt_interrupted_ = false;
  if (attempt_ == Attempt::kNone) {
    ClearMark();
  }
}

void RestoreAttemptGuard::OnOrderlyShutdown() {
  weak_factory_.InvalidateWeakPtrs();
  pending_starts_.clear();
  ClearMark();
  prefs_ = nullptr;
}

void RestoreAttemptGuard::OnMarkDurable() {
  if (attempt_ != Attempt::kCommitting) {
    return;
  }
  attempt_ = Attempt::kRestoring;
  std::vector<base::OnceClosure> starts = std::move(pending_starts_);
  pending_starts_.clear();
  for (base::OnceClosure& start : starts) {
    std::move(start).Run();
  }
}

void RestoreAttemptGuard::ClearMark() {
  settle_timer_.Stop();
  attempt_ = Attempt::kNone;
  if (prefs_ && prefs_->FindPreference(kRestoreAttemptPendingPref)) {
    prefs_->ClearPref(kRestoreAttemptPendingPref);
  }
}

}  // namespace ahoi::session
