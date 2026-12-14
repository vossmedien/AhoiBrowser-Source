// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/library_actions.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/test/base/testing_profile.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "components/bookmarks/browser/bookmark_uuids.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control::library_actions {
namespace {

base::Time At(const char* utc) {
  base::Time time;
  EXPECT_TRUE(base::Time::FromUTCString(utc, &time));
  return time;
}

class DeletionRecorder : public history::HistoryServiceObserver {
 public:
  void OnHistoryDeletions(history::HistoryService*,
                          const history::DeletionInfo& info) override {
    ++deletions_;
    saw_all_history_ |= info.IsAllHistory();
    saw_time_range_ |= info.time_range().IsValid();
    deleted_rows_ += info.deleted_rows().size();
  }

  int deletions_ = 0;
  bool saw_all_history_ = false;
  bool saw_time_range_ = false;
  size_t deleted_rows_ = 0;
};

class HistoryDeleteTest : public testing::Test {
 protected:
  void SetUp() override {
    TestingProfile::Builder builder;
    builder.AddTestingFactory(HistoryServiceFactory::GetInstance(),
                              HistoryServiceFactory::GetDefaultFactory());
    profile_ = builder.Build();
    service_ = HistoryServiceFactory::GetForProfile(
        profile_.get(), ServiceAccessType::EXPLICIT_ACCESS);
    ASSERT_TRUE(service_);
  }

  void Visit(const char* url, const char* utc) {
    service_->AddPage(GURL(url), At(utc), history::SOURCE_BROWSED);
    profile_->BlockUntilHistoryProcessesPendingRequests();
  }

  ControlResult Delete(const base::DictValue& params) {
    base::test::TestFuture<ControlResult> future;
    DeleteHistory(profile_.get(), params, future.GetCallback());
    return future.Take();
  }

  int VisitsOf(const char* url) {
    base::test::TestFuture<history::QueryURLResult> future;
    base::CancelableTaskTracker tracker;
    service_->QueryURL(GURL(url), future.GetCallback(), &tracker);
    const history::QueryURLResult result = future.Take();
    return result.success ? result.row.visit_count() : 0;
  }

  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<TestingProfile> profile_;
  raw_ptr<history::HistoryService> service_ = nullptr;
};

TEST_F(HistoryDeleteTest, RejectsCallsThatDoNotNameAConfirmedSelection) {
  base::DictValue unconfirmed;
  unconfirmed.Set("url", "https://a.test/");
  EXPECT_EQ(ValidateHistoryDelete(unconfirmed).error_code, "invalid_params");

  base::DictValue no_selector;
  no_selector.Set("confirm", true);
  EXPECT_EQ(ValidateHistoryDelete(no_selector).error_code, "invalid_params");

  // An explicit offset would shift the window of what gets deleted.
  base::DictValue shifted;
  shifted.Set("confirm", true);
  shifted.Set("from", "2026-10-29T10:00:00+02:00");
  shifted.Set("to", "2026-10-29T11:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(shifted).error_code, "invalid_params");

  // Every one of these windows reaches further than it reads: small years were
  // reinterpreted, the year 1601 is Chromium's null time, and history treats a
  // null bound as unbounded.
  for (const auto& [from, to] : std::vector<std::pair<const char*, const char*>>{
           {"1601-01-01T00:00:00Z", "1601-01-01T00:00:00Z"},
           {"1600-01-01T00:00:00Z", "1601-01-01T00:00:00Z"},
           {"1601-01-01T00:00:00Z", "2026-10-29T10:00:00Z"},
           {"0001-01-01T00:00:00Z", "0012-12-26T00:00:00Z"},
           {"2026-02-31T00:00:00Z", "2026-03-04T00:00:00Z"},
           {"2026-10-29T25:00:00Z", "2026-10-30T00:00:00Z"},
           {"2026-10-29T11:00:00Z", "2026-10-29T10:00:00Z"},
           {"2026-10-29T10:00:00Z", "2026-10-29T10:00:00Z"},
           {"+026-10-29T10:00:00Z", "2026-10-29T11:00:00Z"},
       }) {
    base::DictValue window;
    window.Set("confirm", true);
    window.Set("from", from);
    window.Set("to", to);
    EXPECT_EQ(ValidateHistoryDelete(window).error_code, "invalid_params")
        << from << " to " << to;
  }

  // A window cannot narrow a URL selection, so asking for that is an error.
  base::DictValue url_and_window;
  url_and_window.Set("confirm", true);
  url_and_window.Set("url", "https://a.test/");
  url_and_window.Set("from", "2026-10-29T10:00:00Z");
  url_and_window.Set("to", "2026-10-29T11:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(url_and_window).error_code, "invalid_params");

  base::DictValue url_of_wrong_type;
  url_of_wrong_type.Set("confirm", true);
  url_of_wrong_type.Set("url", 1);
  url_of_wrong_type.Set("from", "2026-10-29T10:00:00Z");
  url_of_wrong_type.Set("to", "2026-10-29T11:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(url_of_wrong_type).error_code,
            "invalid_params");

  // Two null times would be Chromium's "delete everything" request.
  base::DictValue empty_window;
  empty_window.Set("confirm", true);
  empty_window.Set("from", "1601-01-01T00:00:00Z");
  empty_window.Set("to", "1601-01-01T00:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(empty_window).error_code, "invalid_params");

  base::DictValue reversed;
  reversed.Set("confirm", true);
  reversed.Set("from", "2026-10-29T11:00:00Z");
  reversed.Set("to", "2026-10-29T10:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(reversed).error_code, "invalid_params");

  base::DictValue only_from;
  only_from.Set("confirm", true);
  only_from.Set("from", "2026-10-29T10:00:00Z");
  EXPECT_EQ(ValidateHistoryDelete(only_from).error_code, "invalid_params");

  base::DictValue bad_url;
  bad_url.Set("confirm", true);
  bad_url.Set("url", "not a url");
  EXPECT_EQ(ValidateHistoryDelete(bad_url).error_code, "invalid_params");
}

TEST_F(HistoryDeleteTest, UrlSelectionDeletesEveryVisitOfThatUrlOnly) {
  Visit("https://gone.test/", "2026-10-29 10:00:00");
  Visit("https://gone.test/", "2026-10-29 11:00:00");
  Visit("https://stays.test/", "2026-10-29 10:30:00");

  DeletionRecorder recorder;
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      observation(&recorder);
  observation.Observe(service_.get());

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("url", "https://gone.test/");
  const ControlResult result = Delete(params);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("deleted"), 2);
  EXPECT_EQ(VisitsOf("https://gone.test/"), 0);
  EXPECT_EQ(VisitsOf("https://stays.test/"), 1);
  // Observers forget everything on an all-history deletion, and anything inside
  // a time range on a ranged one: autogenerated search engines go that way. A
  // URL deletion must announce the URL and nothing else.
  EXPECT_EQ(recorder.deletions_, 1);
  EXPECT_FALSE(recorder.saw_all_history_);
  EXPECT_FALSE(recorder.saw_time_range_);
  EXPECT_EQ(recorder.deleted_rows_, 1u);
}

TEST_F(HistoryDeleteTest, UrlSelectionRemovesARowThatOnlyCameFromSync) {
  // Sync stores a row without a visit, so there is nothing to count but the
  // address still has to leave this device.
  service_->AddPageWithDetails(GURL("https://synced.test/"), u"Synced", 1, 0,
                               At("2026-10-29 10:00:00"), false,
                               history::SOURCE_SYNCED);
  profile_->BlockUntilHistoryProcessesPendingRequests();
  ASSERT_EQ(VisitsOf("https://synced.test/"), 1);

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("url", "https://synced.test/");
  const ControlResult result = Delete(params);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("deleted"), 0);
  EXPECT_EQ(VisitsOf("https://synced.test/"), 0);
}

TEST_F(HistoryDeleteTest, SearchRefusesABoundItCouldOnlyIgnore) {
  base::DictValue wrong_type;
  wrong_type.Set("from", 123);
  base::test::TestFuture<ControlResult> wrong_type_answer;
  SearchHistory(profile_.get(), wrong_type, wrong_type_answer.GetCallback());
  EXPECT_EQ(wrong_type_answer.Take().error_code, "invalid_params");

  base::DictValue null_time;
  null_time.Set("to", "1601-01-01T00:00:00Z");
  base::test::TestFuture<ControlResult> null_time_answer;
  SearchHistory(profile_.get(), null_time, null_time_answer.GetCallback());
  EXPECT_EQ(null_time_answer.Take().error_code, "invalid_params");
}

TEST_F(HistoryDeleteTest, UnknownUrlDeletesNothing) {
  Visit("https://stays.test/", "2026-10-29 10:30:00");

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("url", "https://never-seen.test/");
  const ControlResult result = Delete(params);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("deleted"), 0);
  EXPECT_EQ(VisitsOf("https://stays.test/"), 1);
}

TEST_F(HistoryDeleteTest, RespectsThePolicyThatLocksTheHistoryPage) {
  Visit("https://stays.test/", "2026-10-29 10:30:00");
  profile_->GetPrefs()->SetBoolean(prefs::kAllowDeletingBrowserHistory, false);

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("url", "https://stays.test/");
  EXPECT_EQ(Delete(params).error_code, "conflict");
  EXPECT_EQ(VisitsOf("https://stays.test/"), 1);
}

TEST_F(HistoryDeleteTest, AcceptsTheTimestampsHistorySearchReports) {
  Visit("https://inside.test/", "2026-10-29 10:00:00");

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("from", "2026-10-29T09:59:59.500Z");
  params.Set("to", "2026-10-29T10:00:00.500Z");
  const ControlResult result = Delete(params);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("deleted"), 1);
  EXPECT_EQ(VisitsOf("https://inside.test/"), 0);
}

TEST_F(HistoryDeleteTest, RangeSelectionKeepsVisitsOutsideTheWindow) {
  Visit("https://before.test/", "2026-10-29 09:00:00");
  Visit("https://inside.test/", "2026-10-29 10:00:00");
  Visit("https://inside.test/", "2026-10-29 10:10:00");
  Visit("https://after.test/", "2026-10-29 12:00:00");

  base::DictValue params;
  params.Set("confirm", true);
  params.Set("from", "2026-10-29T09:30:00Z");
  params.Set("to", "2026-10-29T11:00:00Z");
  const ControlResult result = Delete(params);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("deleted"), 2);
  EXPECT_EQ(VisitsOf("https://inside.test/"), 0);
  EXPECT_EQ(VisitsOf("https://before.test/"), 1);
  EXPECT_EQ(VisitsOf("https://after.test/"), 1);
}

TEST_F(HistoryDeleteTest, MissingProfileFailsInsteadOfClaimingADeletion) {
  base::DictValue params;
  params.Set("confirm", true);
  params.Set("url", "https://a.test/");
  base::test::TestFuture<ControlResult> future;
  DeleteHistory(nullptr, params, future.GetCallback());
  EXPECT_EQ(future.Take().error_code, "internal");
}

TEST(LibraryActionsTest, TheBookmarkRootIsNotAddressable) {
  const std::string root = bookmarks::kRootNodeUuid;
  EXPECT_FALSE(ParseBookmarkId(root + "/local").has_value());
  EXPECT_FALSE(ParseBookmarkId(root + "/account").has_value());
  EXPECT_TRUE(
      ParseBookmarkId(std::string(bookmarks::kBookmarkBarNodeUuid) + "/local")
          .has_value());
}

TEST(LibraryActionsTest, OpeningADownloadRequiresConfirm) {
  ControlParams params;
  params.Set("downloadId", "1");
  EXPECT_EQ(OpenDownload(nullptr, params).error_code, "invalid_params");
  params.Set("confirm", false);
  EXPECT_EQ(OpenDownload(nullptr, params).error_code, "invalid_params");
}

}  // namespace
}  // namespace ahoi::control::library_actions
