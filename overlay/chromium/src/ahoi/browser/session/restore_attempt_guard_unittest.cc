// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/restore_attempt_guard.h"

#include <memory>

#include "ahoi/browser/session/session_prefs.h"
#include "base/functional/bind.h"
#include "base/test/task_environment.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::session {
namespace {

class RestoreAttemptGuardTest : public ::testing::Test {
 public:
  void SetUp() override { RegisterProfilePrefs(prefs_.registry()); }

 protected:
  base::OnceClosure CountStart() {
    return base::BindOnce([](int* starts) { ++*starts; }, &starts_);
  }
  bool MarkSet() const {
    return prefs_.GetBoolean(kRestoreAttemptPendingPref);
  }
  // A new process: whatever the previous guard left in the preferences.
  std::unique_ptr<RestoreAttemptGuard> NextStart() {
    return std::make_unique<RestoreAttemptGuard>(&prefs_);
  }

  base::test::SingleThreadTaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  sync_preferences::TestingPrefServiceSyncable prefs_;
  int starts_ = 0;
};

TEST_F(RestoreAttemptGuardTest, CleanProfileReportsNothing) {
  RestoreAttemptGuard guard(&prefs_);
  EXPECT_FALSE(guard.previous_attempt_interrupted());
  EXPECT_FALSE(MarkSet());
}

TEST_F(RestoreAttemptGuardTest, MarkIsSetBeforeTheRestoreStarts) {
  RestoreAttemptGuard guard(&prefs_);
  guard.BeginAttempt(CountStart());
  // The mark is set at once; the restore waits for the commit.
  EXPECT_TRUE(MarkSet());
  EXPECT_EQ(0, starts_);
  task_environment_.RunUntilIdle();
  EXPECT_EQ(1, starts_);
  EXPECT_TRUE(MarkSet());
}

TEST_F(RestoreAttemptGuardTest, EndDuringTheCommitIsDetected) {
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    // The process ends here: no shutdown, the guard just goes away.
  }
  EXPECT_EQ(0, starts_);
  EXPECT_TRUE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, EndDuringTheRestoreIsDetected) {
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    task_environment_.RunUntilIdle();
  }
  EXPECT_TRUE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, EndDuringTheSettleDelayIsDetected) {
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    task_environment_.RunUntilIdle();
    guard.OnRestoreFinished();
    task_environment_.FastForwardBy(kRestoreSettleDelay - base::Seconds(1));
    EXPECT_TRUE(MarkSet());
  }
  EXPECT_TRUE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, MarkIsClearedAfterTheSettleDelay) {
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    task_environment_.RunUntilIdle();
    guard.OnRestoreFinished();
    task_environment_.FastForwardBy(kRestoreSettleDelay);
    EXPECT_FALSE(MarkSet());
  }
  EXPECT_FALSE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, OrderlyShutdownIsNotAnInterruption) {
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    task_environment_.RunUntilIdle();
    guard.OnOrderlyShutdown();
    EXPECT_FALSE(MarkSet());
  }
  EXPECT_FALSE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, ShutdownDuringTheCommitDropsTheRestore) {
  RestoreAttemptGuard guard(&prefs_);
  guard.BeginAttempt(CountStart());
  guard.OnOrderlyShutdown();
  task_environment_.RunUntilIdle();
  EXPECT_EQ(0, starts_);
  EXPECT_FALSE(MarkSet());
}

TEST_F(RestoreAttemptGuardTest, RestoreEventsOutsideAnAttemptAreIgnored) {
  prefs_.SetBoolean(kRestoreAttemptPendingPref, true);
  RestoreAttemptGuard guard(&prefs_);
  ASSERT_TRUE(guard.previous_attempt_interrupted());
  // Reopening a closed tab reports the same event; it must not clear the
  // finding of the previous start.
  guard.OnRestoreFinished();
  task_environment_.FastForwardBy(kRestoreSettleDelay * 2);
  EXPECT_TRUE(MarkSet());
  EXPECT_TRUE(guard.previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, DecliningClearsTheFinding) {
  prefs_.SetBoolean(kRestoreAttemptPendingPref, true);
  {
    RestoreAttemptGuard guard(&prefs_);
    ASSERT_TRUE(guard.previous_attempt_interrupted());
    guard.DeclineInterruptedSession();
    EXPECT_FALSE(guard.previous_attempt_interrupted());
    EXPECT_FALSE(MarkSet());
  }
  EXPECT_FALSE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, ContinuingAnywayIsANewAttempt) {
  prefs_.SetBoolean(kRestoreAttemptPendingPref, true);
  {
    RestoreAttemptGuard guard(&prefs_);
    guard.BeginAttempt(CountStart());
    EXPECT_FALSE(guard.previous_attempt_interrupted());
    task_environment_.RunUntilIdle();
    EXPECT_EQ(1, starts_);
    // It ends the browser again.
  }
  EXPECT_TRUE(NextStart()->previous_attempt_interrupted());
}

TEST_F(RestoreAttemptGuardTest, SecondStartDuringTheCommitWaitsToo) {
  RestoreAttemptGuard guard(&prefs_);
  guard.BeginAttempt(CountStart());
  guard.BeginAttempt(CountStart());
  EXPECT_EQ(0, starts_);
  task_environment_.RunUntilIdle();
  EXPECT_EQ(2, starts_);
}

TEST_F(RestoreAttemptGuardTest, StartDuringARunningRestoreRunsAtOnce) {
  RestoreAttemptGuard guard(&prefs_);
  guard.BeginAttempt(CountStart());
  task_environment_.RunUntilIdle();
  guard.BeginAttempt(CountStart());
  EXPECT_EQ(2, starts_);
}

TEST_F(RestoreAttemptGuardTest, NewAttemptDuringTheSettleDelayKeepsTheMark) {
  RestoreAttemptGuard guard(&prefs_);
  guard.BeginAttempt(CountStart());
  task_environment_.RunUntilIdle();
  guard.OnRestoreFinished();
  task_environment_.FastForwardBy(kRestoreSettleDelay - base::Seconds(1));
  guard.BeginAttempt(CountStart());
  task_environment_.FastForwardBy(kRestoreSettleDelay);
  // The first attempt's delay must not clear the second attempt's mark.
  EXPECT_EQ(2, starts_);
  EXPECT_TRUE(MarkSet());
  guard.OnRestoreFinished();
  task_environment_.FastForwardBy(kRestoreSettleDelay);
  EXPECT_FALSE(MarkSet());
}

TEST_F(RestoreAttemptGuardTest, WithoutPreferencesTheRestoreRunsUnguarded) {
  RestoreAttemptGuard guard(nullptr);
  EXPECT_FALSE(guard.previous_attempt_interrupted());
  guard.BeginAttempt(CountStart());
  EXPECT_EQ(1, starts_);
  guard.OnRestoreFinished();
  guard.DeclineInterruptedSession();
  guard.OnOrderlyShutdown();
}

}  // namespace
}  // namespace ahoi::session
