// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Shared contract test for the four action packages of the control surface
// (WP-08, WP-10, WP-11, WP-12). Every case runs without a browser: it covers the
// parts a handler must decide before it touches profile state, namely parameter
// validation, the published error codes and the pure id/vocabulary helpers.
// Actions that need a live Profile are covered by the browser tests of their
// packages.

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/control/handlers/devtools_actions.h"
#include "ahoi/browser/control/handlers/library_actions.h"
#include "ahoi/browser/control/handlers/session_actions.h"
#include "ahoi/browser/control/handlers/settings_actions.h"
#include "ahoi/browser/privacy/privacy_mode_service.h"
#include "base/functional/bind.h"
#include "base/uuid.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

using devtools_actions::AddHttpAuthCredential;
using devtools_actions::OpenDevTools;
using devtools_actions::RemoveHttpAuthCredential;
using library_actions::BookmarkId;
using library_actions::CreateBookmark;
using library_actions::ValidateHistoryDelete;
using library_actions::FormatBookmarkId;
using library_actions::ParseBookmarkId;
using library_actions::PauseDownload;
using library_actions::SearchHistory;
using session_actions::ExportWorkspace;
using session_actions::ImportWorkspace;
using session_actions::ListSessions;
using session_actions::RestoreSession;
using session_actions::SaveSession;
using session_actions::SyncStatus;
using session_actions::TriggerSync;
using settings_actions::GetOrSetPrivacyMode;
using settings_actions::GetSetting;
using settings_actions::IsAllowedSettingKey;
using settings_actions::ParsePrivacyModeValue;
using settings_actions::PrivacyModeValueName;
using settings_actions::SetSetting;

// Fails with the produced error code and message, so a contract drift is
// visible in the test output instead of only in a boolean.
void ExpectError(const ControlResult& result, const std::string& code) {
  ASSERT_FALSE(result.ok) << "expected error " << code;
  EXPECT_EQ(result.error_code, code) << result.error_message;
}

ControlParams Params(std::initializer_list<std::pair<std::string, base::Value>>
                         members) {
  ControlParams params;
  for (const auto& member : members) {
    params.Set(member.first, member.second.Clone());
  }
  return params;
}

// Runs a deferred profile tool whose answer is decided before any I/O, which is
// every case here: without a profile nothing reaches the thread pool.
ControlResult RunNow(void (*tool)(Profile*, const ControlParams&,
                                  DeferredCompletion),
                     const ControlParams& params) {
  std::optional<ControlResult> answer;
  tool(nullptr, params,
       base::BindOnce(
           [](std::optional<ControlResult>* out, ControlResult result) {
             *out = std::move(result);
           },
           &answer));
  EXPECT_TRUE(answer.has_value()) << "the tool did not answer synchronously";
  return answer ? std::move(*answer) : ControlResult::Error("internal", "none");
}

TEST(ControlSettingsActionsTest, AllowlistIsExplicit) {
  EXPECT_TRUE(IsAllowedSettingKey(settings_actions::kSettingGlassEnabled));
  EXPECT_TRUE(IsAllowedSettingKey(settings_actions::kSettingSidebarDensity));
  EXPECT_TRUE(IsAllowedSettingKey(settings_actions::kSettingPrivacyMode));
  EXPECT_FALSE(IsAllowedSettingKey("ahoi.control.enabled"));
  EXPECT_FALSE(IsAllowedSettingKey("ahoi.control.tokens"));
  EXPECT_FALSE(IsAllowedSettingKey(""));
}

TEST(ControlSettingsActionsTest, PrivacyVocabularyRoundTrips) {
  EXPECT_EQ(PrivacyModeValueName(privacy::PrivacyMode::kChromiumCompatible),
            "standard");
  EXPECT_EQ(PrivacyModeValueName(privacy::PrivacyMode::kStrict),
            "more_protection");
  ASSERT_TRUE(ParsePrivacyModeValue("standard").has_value());
  EXPECT_EQ(*ParsePrivacyModeValue("standard"),
            privacy::PrivacyMode::kChromiumCompatible);
  ASSERT_TRUE(ParsePrivacyModeValue("more_protection").has_value());
  EXPECT_EQ(*ParsePrivacyModeValue("more_protection"),
            privacy::PrivacyMode::kStrict);
  // The schema publishes a third mode the product does not have.
  EXPECT_FALSE(ParsePrivacyModeValue("max_compatibility").has_value());
  EXPECT_FALSE(ParsePrivacyModeValue("").has_value());
}

TEST(ControlSettingsActionsTest, RejectsKeysOutsideTheAllowlist) {
  ControlParams params = Params({{"key", base::Value("ahoi.control.enabled")}});
  ExpectError(GetSetting(nullptr, params), "not_allowed");

  ControlParams set = Params({{"key", base::Value("ahoi.control.enabled")},
                              {"value", base::Value(true)}});
  ExpectError(SetSetting(nullptr, set), "not_allowed");
}

TEST(ControlSettingsActionsTest, ValidatesRequiredMembers) {
  ExpectError(GetSetting(nullptr, ControlParams()), "invalid_params");
  ExpectError(GetSetting(nullptr, Params({{"key", base::Value("")}})),
              "invalid_params");

  ControlParams missing_value =
      Params({{"key", base::Value(settings_actions::kSettingGlassEnabled)}});
  ExpectError(SetSetting(nullptr, missing_value), "invalid_params");
}

TEST(ControlSettingsActionsTest, MissingProfileIsNotACrash) {
  ControlParams get = Params(
      {{"key", base::Value(settings_actions::kSettingGlassEnabled)}});
  ExpectError(GetSetting(nullptr, get), "internal");

  ControlParams set = Params(
      {{"key", base::Value(settings_actions::kSettingGlassEnabled)},
       {"value", base::Value(true)}});
  ExpectError(SetSetting(nullptr, set), "internal");

  ExpectError(GetOrSetPrivacyMode(nullptr, ControlParams()), "internal");
}

TEST(ControlSettingsActionsTest, PrivacyModeRejectsUnrepresentableValues) {
  ControlParams params = Params({{"mode", base::Value("max_compatibility")}});
  ExpectError(GetOrSetPrivacyMode(nullptr, params), "unsupported");
}

TEST(ControlLibraryActionsTest, BookmarkIdsRoundTripPerStorage) {
  const base::Uuid uuid = base::Uuid::GenerateRandomV4();
  const std::string local = FormatBookmarkId(BookmarkId{uuid, false});
  const std::string account = FormatBookmarkId(BookmarkId{uuid, true});
  EXPECT_EQ(local, uuid.AsLowercaseString() + "/local");
  EXPECT_EQ(account, uuid.AsLowercaseString() + "/account");

  const std::optional<BookmarkId> parsed_local = ParseBookmarkId(local);
  ASSERT_TRUE(parsed_local.has_value());
  EXPECT_EQ(*parsed_local, (BookmarkId{uuid, false}));
  const std::optional<BookmarkId> parsed_account = ParseBookmarkId(account);
  ASSERT_TRUE(parsed_account.has_value());
  EXPECT_EQ(*parsed_account, (BookmarkId{uuid, true}));
}

TEST(ControlLibraryActionsTest, BookmarkIdsRejectForeignShapes) {
  EXPECT_FALSE(ParseBookmarkId("").has_value());
  EXPECT_FALSE(ParseBookmarkId("bookmark_bar").has_value());
  EXPECT_FALSE(
      ParseBookmarkId(base::Uuid::GenerateRandomV4().AsLowercaseString())
          .has_value());
  EXPECT_FALSE(ParseBookmarkId("not-a-uuid/local").has_value());
  EXPECT_FALSE(
      ParseBookmarkId(base::Uuid::GenerateRandomV4().AsLowercaseString() +
                      "/elsewhere")
          .has_value());
}

TEST(ControlLibraryActionsTest, CreateBookmarkValidatesItsContract) {
  ExpectError(CreateBookmark(nullptr, ControlParams()), "invalid_params");
  ExpectError(CreateBookmark(nullptr, Params({{"title", base::Value("")}})),
              "invalid_params");
  ExpectError(CreateBookmark(nullptr,
                             Params({{"title", base::Value(std::string(201,
                                                                      'x'))}})),
              "invalid_params");
  // A bookmark needs a URL, a folder must not have one.
  ExpectError(CreateBookmark(nullptr, Params({{"title", base::Value("t")}})),
              "invalid_params");
  ExpectError(CreateBookmark(nullptr,
                             Params({{"title", base::Value("t")},
                                     {"kind", base::Value("folder")},
                                     {"url", base::Value("https://a.test/")}})),
              "invalid_params");
  ExpectError(CreateBookmark(nullptr,
                             Params({{"title", base::Value("t")},
                                     {"kind", base::Value("tab")},
                                     {"url", base::Value("https://a.test/")}})),
              "invalid_params");
  ExpectError(CreateBookmark(nullptr,
                             Params({{"title", base::Value("t")},
                                     {"url", base::Value("not a url")}})),
              "invalid_params");
  // A valid contract reaches the profile boundary.
  ExpectError(CreateBookmark(nullptr,
                             Params({{"title", base::Value("t")},
                                     {"url", base::Value("https://a.test/")}})),
              "internal");
}

TEST(ControlLibraryActionsTest, DownloadsNeedANumericId) {
  ExpectError(PauseDownload(nullptr, ControlParams()), "invalid_params");
  ExpectError(PauseDownload(nullptr,
                            Params({{"downloadId", base::Value("x")}})),
              "invalid_params");
  ExpectError(PauseDownload(nullptr,
                            Params({{"downloadId", base::Value("7")}})),
              "internal");
}

TEST(ControlLibraryActionsTest, HistorySearchValidatesBeforeItQueries) {
  ExpectError(SearchHistory(nullptr, Params({{"limit", base::Value(0)}})),
              "invalid_params");
  ExpectError(SearchHistory(nullptr, Params({{"limit", base::Value(1001)}})),
              "invalid_params");
  ExpectError(SearchHistory(nullptr, Params({{"query", base::Value(1)}})),
              "invalid_params");
  ExpectError(SearchHistory(nullptr,
                            Params({{"from", base::Value("2026-10-29")}})),
              "invalid_params");
  ExpectError(SearchHistory(nullptr,
                            Params({{"to", base::Value("29.10.2026")}})),
              "invalid_params");
}

TEST(ControlLibraryActionsTest, HistoryDeleteRequiresConfirmation) {
  ExpectError(ValidateHistoryDelete(
                  Params({{"url", base::Value("https://a.test/")}})),
              "invalid_params");
  ExpectError(ValidateHistoryDelete(
                  Params({{"confirm", base::Value(false)},
                          {"url", base::Value("https://a.test/")}})),
              "invalid_params");
  // Confirmation without a selector is still a contract error.
  ExpectError(ValidateHistoryDelete(Params({{"confirm", base::Value(true)}})),
              "invalid_params");
  EXPECT_TRUE(ValidateHistoryDelete(
                  Params({{"confirm", base::Value(true)},
                          {"url", base::Value("https://a.test/")}}))
                  .ok);
}

TEST(ControlSessionActionsTest, ExportRequiresUuidAndAbsolutePath) {
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  ExpectError(RunNow(&ExportWorkspace, ControlParams()), "invalid_params");
  ExpectError(
      RunNow(&ExportWorkspace, Params({{"workspaceId", base::Value(uuid)}})),
      "invalid_params");
  ExpectError(
      RunNow(&ExportWorkspace, Params({{"workspaceId", base::Value("nope")},
                                       {"path", base::Value("/tmp/a.json")}})),
      "invalid_params");
  ExpectError(RunNow(&ExportWorkspace,
                     Params({{"workspaceId", base::Value(uuid)},
                             {"path", base::Value("relative.json")}})),
              "invalid_params");
  ExpectError(
      RunNow(&ExportWorkspace, Params({{"workspaceId", base::Value(uuid)},
                                       {"path", base::Value("/tmp/a.json")}})),
      "internal");
}

TEST(ControlSessionActionsTest, ImportRejectsReplaceAndUnknownModes) {
  ExpectError(
      RunNow(&ImportWorkspace, Params({{"path", base::Value("/tmp/a.json")}})),
      "invalid_params");
  ExpectError(
      RunNow(&ImportWorkspace, Params({{"path", base::Value("/tmp/a.json")},
                                       {"mode", base::Value("overwrite")}})),
      "invalid_params");
  ExpectError(
      RunNow(&ImportWorkspace, Params({{"path", base::Value("/tmp/a.json")},
                                       {"mode", base::Value("replace")}})),
      "unsupported");
}

TEST(ControlSessionActionsTest, SessionsHaveNoNamedStore) {
  ExpectError(RestoreSession(nullptr, ControlParams()), "invalid_params");
  ExpectError(RestoreSession(nullptr,
                             Params({{"sessionId", base::Value("s")}})),
              "unsupported");
  ExpectError(SaveSession(nullptr, ControlParams()), "unsupported");
  ExpectError(SaveSession(nullptr,
                          Params({{"name",
                                   base::Value(std::string(121, 'n'))}})),
              "invalid_params");
}

TEST(ControlSessionActionsTest, SyncNeedsAProfile) {
  ExpectError(SyncStatus(nullptr, ControlParams()), "internal");
  ExpectError(TriggerSync(nullptr, ControlParams()), "internal");
  ExpectError(ListSessions(nullptr, ControlParams()), "internal");
}

TEST(ControlDevtoolsActionsTest, DevtoolsNeedATab) {
  ExpectError(OpenDevTools(nullptr, ControlParams()), "invalid_params");
  ExpectError(OpenDevTools(nullptr, Params({{"tabId", base::Value("7")}})),
              "not_found");
}

TEST(ControlDevtoolsActionsTest, HttpAuthAddNeverStoresSecrets) {
  ExpectError(AddHttpAuthCredential(nullptr, ControlParams()),
              "invalid_params");
  ExpectError(AddHttpAuthCredential(nullptr,
                                    Params({{"realm", base::Value("r")},
                                            {"username", base::Value("u")}})),
              "invalid_params");
  ExpectError(AddHttpAuthCredential(nullptr,
                                    Params({{"realm", base::Value("r")},
                                            {"username", base::Value("u")},
                                            {"secretRef",
                                             base::Value("ref")}})),
              "unsupported");
}

TEST(ControlDevtoolsActionsTest, HttpAuthRemoveNeedsRealmAndUsername) {
  ExpectError(RemoveHttpAuthCredential(nullptr, ControlParams()),
              "invalid_params");
  ExpectError(RemoveHttpAuthCredential(nullptr,
                                       Params({{"realm", base::Value("r")}})),
              "invalid_params");
  ExpectError(RemoveHttpAuthCredential(nullptr,
                                       Params({{"realm", base::Value("r")},
                                               {"username",
                                                base::Value("u")}})),
              "internal");
}

}  // namespace
}  // namespace ahoi::control
