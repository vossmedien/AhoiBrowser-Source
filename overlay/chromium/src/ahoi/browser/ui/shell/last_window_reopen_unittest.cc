// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/last_window_reopen.h"

#include <optional>

#include "base/files/file_path.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::last_window {
namespace {

base::FilePath Default() {
  return base::FilePath(FILE_PATH_LITERAL("/data/Default"));
}
base::FilePath Other() {
  return base::FilePath(FILE_PATH_LITERAL("/data/Profile 1"));
}
constexpr int32_t kEntry = 41;
constexpr int32_t kNewerEntry = 57;

// R27: closing the last window keeps its pages for the next new window.
TEST(LastWindowReopenTest, LastWindowWithRecordedPagesIsRestoredOnce) {
  ReopenTracker tracker;
  tracker.OnWindowClosed(Default(), /*was_last_window=*/true,
                         /*restore_entry_id=*/kEntry, /*quitting=*/false);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Other()), std::nullopt);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), kEntry);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), std::nullopt);
}

TEST(LastWindowReopenTest, NoOfferForAnotherWindowEmptyWindowOrQuit) {
  ReopenTracker tracker;
  tracker.OnWindowClosed(Default(), /*was_last_window=*/false, kEntry, false);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), std::nullopt);
  // An empty Ahoi window leaves no restore entry.
  tracker.OnWindowClosed(Default(), true, /*restore_entry_id=*/std::nullopt,
                         false);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), std::nullopt);
  // Quitting is the startup policy's business (issue #68).
  tracker.OnWindowClosed(Default(), true, kEntry, /*quitting=*/true);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), std::nullopt);
}

TEST(LastWindowReopenTest, AnyOpenedWindowEndsTheOffer) {
  ReopenTracker tracker;
  tracker.OnWindowClosed(Default(), true, kEntry, false);
  tracker.OnWindowOpened(Default());
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), std::nullopt);
}

TEST(LastWindowReopenTest, LaterCloseReplacesAnOlderOffer) {
  ReopenTracker tracker;
  tracker.OnWindowClosed(Default(), true, kEntry, false);
  tracker.OnWindowClosed(Default(), true, /*restore_entry_id=*/std::nullopt,
                         false);
  EXPECT_FALSE(tracker.HasPendingRestoreForTesting(Default()));
  tracker.OnWindowClosed(Default(), true, kEntry, false);
  tracker.OnWindowClosed(Default(), true, kNewerEntry, false);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), kNewerEntry);
}

TEST(LastWindowReopenTest, ProfilesAreIndependent) {
  ReopenTracker tracker;
  tracker.OnWindowClosed(Default(), true, kEntry, false);
  tracker.OnWindowClosed(Other(), true, kNewerEntry, false);
  tracker.OnWindowOpened(Other());
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Default()), kEntry);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(Other()), std::nullopt);
  tracker.OnWindowClosed(base::FilePath(), true, kEntry, false);
  EXPECT_EQ(tracker.ConsumeRestoreOnReopen(base::FilePath()), std::nullopt);
}

}  // namespace
}  // namespace ahoi::last_window
