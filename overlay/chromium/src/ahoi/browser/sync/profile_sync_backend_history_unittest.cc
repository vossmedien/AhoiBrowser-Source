// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>

#include "ahoi/browser/sync/profile_sync_backend.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

constexpr char kDevice[] = "a8000000-0000-4000-8000-000000000001";
constexpr char kSession[] = "a8000000-0000-4000-8000-000000000002";
constexpr char kEarly[] = "https://early.test/";
constexpr char kLate[] = "https://late.test/";

class ProfileSyncBackendHistoryTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(directory_.CreateUniqueTempDir());
    backend_ = std::make_unique<ProfileSyncBackend>(
        directory_.GetPath().AppendASCII("history.sqlite"),
        base::Uuid::ParseLowercase(kDevice),
        base::Uuid::ParseLowercase(kSession), "History test",
        /*transport_enabled=*/false, /*history_retention_days=*/90,
        /*bookmark_sync_enabled=*/false,
        /*profile_authorization=*/base::BindRepeating([] { return true; }));
    ASSERT_TRUE(backend_->Initialize().has_value());
    now_ = base::Time::Now();
    ASSERT_TRUE(backend_
                    ->AddHistoryVisit(kEarly, "Early", now_ - base::Hours(3),
                                      "link", 1)
                    .has_value());
    ASSERT_TRUE(backend_
                    ->AddHistoryVisit(kLate, "Late", now_ - base::Hours(1),
                                      "link", 2)
                    .has_value());
  }

  void TearDown() override {
    backend_.reset();
    task_environment_.RunUntilIdle();
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir directory_;
  std::unique_ptr<ProfileSyncBackend> backend_;
  base::Time now_;
};

TEST_F(ProfileSyncBackendHistoryTest, AVisitIsLiveUntilItIsTombstoned) {
  EXPECT_TRUE(backend_->HasLiveHistoryRecord(kEarly));

  ASSERT_TRUE(backend_
                  ->TombstoneHistory({kEarly}, base::Time(), base::Time(),
                                     /*all_history=*/false)
                  .has_value());

  EXPECT_FALSE(backend_->HasLiveHistoryRecord(kEarly));
  EXPECT_TRUE(backend_->HasLiveHistoryRecord(kLate));
  EXPECT_FALSE(backend_->HasLiveHistoryRecord("https://unknown.test/"));
}

TEST_F(ProfileSyncBackendHistoryTest, AWindowWithoutABeginStillEndsAtItsEnd) {
  ASSERT_TRUE(backend_
                  ->TombstoneHistory({}, base::Time(),
                                     now_ - base::Hours(2),
                                     /*all_history=*/false)
                  .has_value());

  EXPECT_FALSE(backend_->HasLiveHistoryRecord(kEarly));
  EXPECT_TRUE(backend_->HasLiveHistoryRecord(kLate));
}

TEST_F(ProfileSyncBackendHistoryTest, AWindowSelectsEveryVisitInsideIt) {
  ASSERT_TRUE(backend_
                  ->TombstoneHistory({}, now_ - base::Hours(4),
                                     now_ - base::Minutes(30),
                                     /*all_history=*/false)
                  .has_value());

  EXPECT_FALSE(backend_->HasLiveHistoryRecord(kEarly));
  EXPECT_FALSE(backend_->HasLiveHistoryRecord(kLate));
}

}  // namespace
}  // namespace ahoi::sync
