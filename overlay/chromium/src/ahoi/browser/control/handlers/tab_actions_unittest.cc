// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/tab_actions.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/test/navigation_simulator.h"
#include "net/base/net_errors.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control::tab_actions {
namespace {

// The readers and the store-result mapping are the whole contract of the
// action layer that can be checked without a browser: the service-bound paths
// need the SessionBridge/TabStripModel harness of the desktop browsertests.
ControlParams Params(std::string_view key, base::Value value) {
  ControlParams params;
  params.Set(key, std::move(value));
  return params;
}

// The tests read more naturally with plain literals; base::Value has no
// implicit conversion from const char* in this revision.
ControlParams Params(std::string_view key, std::string_view value) {
  return Params(key, base::Value(value));
}

ControlParams Params(std::string_view key, int value) {
  return Params(key, base::Value(value));
}


ControlParams BoolParam(std::string_view key, bool value) {
  ControlParams params;
  params.Set(key, value);
  return params;
}

ControlParams EmptyParams() {
  return ControlParams();
}

constexpr char kTabId[] = "00000000-0000-4000-8000-000000000001";
constexpr char kWorkspaceId[] = "00000000-0000-4000-8000-000000000002";
constexpr char kArchiveId[] = "00000000-0000-4000-8000-000000000003";

// "ok" for an accepted result, the catalog code otherwise.
std::string Code(const std::optional<ControlResult>& result) {
  return result ? result->error_code : std::string("ok");
}

class NavigationWaiterTest : public ChromeRenderViewHostTestHarness {
 protected:
  NavigationWaiterTest()
      : ChromeRenderViewHostTestHarness(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  std::unique_ptr<content::NavigationSimulator> StartWaiting(
      NavigationWait wait,
      base::test::TestFuture<ControlResult>& result) {
    std::unique_ptr<content::NavigationSimulator> navigation =
        content::NavigationSimulator::CreateBrowserInitiated(
            GURL("https://start.example/"), web_contents());
    navigation->Start();
    WaitForNavigation(web_contents(), wait,
                      navigation->GetNavigationHandle()->GetNavigationId(),
                      base::Seconds(30), result.GetCallback());
    return navigation;
  }
};

TEST_F(NavigationWaiterTest, ARedirectReportsItsTarget) {
  base::test::TestFuture<ControlResult> result;
  auto navigation = StartWaiting(NavigationWait::kCommit, result);
  navigation->Redirect(GURL("https://target.example/"));
  navigation->Commit();
  ASSERT_TRUE(result.Get().ok);
  EXPECT_EQ(*result.Get().value.FindString("committedUrl"),
            "https://target.example/");
}

TEST_F(NavigationWaiterTest, LoadWaitsPastTheCommit) {
  base::test::TestFuture<ControlResult> result;
  auto navigation = StartWaiting(NavigationWait::kLoad, result);
  navigation->SetKeepLoading(true);
  navigation->Commit();
  EXPECT_FALSE(result.IsReady());
  navigation->StopLoading();
  EXPECT_TRUE(result.Get().ok);
}

TEST_F(NavigationWaiterTest, ANavigationThatDoesNotCommitIsAnError) {
  base::test::TestFuture<ControlResult> result;
  auto navigation = StartWaiting(NavigationWait::kCommit, result);
  navigation->AbortCommit();
  ASSERT_FALSE(result.Get().ok);
  EXPECT_EQ(result.Get().error_code, "job_failed");
}

TEST_F(NavigationWaiterTest, AnErrorPageIsAnError) {
  base::test::TestFuture<ControlResult> result;
  auto navigation = StartWaiting(NavigationWait::kCommit, result);
  navigation->Fail(net::ERR_CONNECTION_REFUSED);
  navigation->CommitErrorPage();
  ASSERT_FALSE(result.Get().ok);
  EXPECT_EQ(result.Get().error_code, "job_failed");
}

TEST_F(NavigationWaiterTest, AHangingNavigationEndsWithTheBudget) {
  base::test::TestFuture<ControlResult> result;
  auto navigation = StartWaiting(NavigationWait::kCommit, result);
  task_environment()->FastForwardBy(base::Seconds(31));
  ASSERT_TRUE(result.IsReady());
  EXPECT_EQ(result.Get().error_code, "job_failed");
  navigation->AbortCommit();
}

}  // namespace

TEST(TabActionsTest, ReadNavigationUrlRejectsMissingEmptyAndForeignSchemes) {
  GURL url;
  EXPECT_EQ(Code(ReadNavigationUrl(EmptyParams(), &url)), "invalid_params");
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", ""), &url)), "invalid_params");
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", "not a url"), &url)),
            "invalid_params");
  // Script and local-file URLs stay outside the surface.
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", "javascript:alert(1)"), &url)),
            "unsupported");
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", "file:///etc/passwd"), &url)),
            "unsupported");
}

TEST(TabActionsTest, ReadNavigationUrlAcceptsBrowserSchemes) {
  GURL url;
  EXPECT_EQ(Code(ReadNavigationUrl(
                Params("url", "https://example.test/a?b=1"), &url)),
            "ok");
  EXPECT_EQ(url.spec(), "https://example.test/a?b=1");
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", "chrome://settings/"), &url)),
            "ok");
  EXPECT_EQ(Code(ReadNavigationUrl(Params("url", "about:blank"), &url)), "ok");
}

TEST(TabActionsTest, ReadNavigationUrlRefusesUrlsThatActOnTheBrowser) {
  for (const char* text :
       {"chrome://quit/", "chrome://restart/", "chrome://quit/anything",
        "CHROME://QUIT/", "about:quit", "about:restart", "chrome://kill/",
        "chrome://hang/", "chrome://crash/",
        "chrome://inducebrowsercrashforrealz/", "chrome://uithreadhang/",
        "chrome://gpucrash/", "chrome://gpuhang/", "chrome://gpuclean/",
        "chrome://memory-pressure-critical/", "about:crash", "about:gpucrash",
        "about:inducebrowsercrashforrealz"}) {
    ControlParams params;
    params.Set("url", text);
    GURL url;
    const std::optional<ControlResult> error =
        ReadNavigationUrl(params, &url);
    ASSERT_TRUE(error.has_value()) << text;
    EXPECT_EQ(error->error_code, "unsupported") << text;
  }
}

TEST(TabActionsTest, ReadConfirmRequiresExactlyTrue) {
  EXPECT_EQ(Code(ReadConfirm(EmptyParams())), "invalid_params");
  EXPECT_EQ(Code(ReadConfirm(BoolParam("confirm", false))), "invalid_params");
  EXPECT_EQ(Code(ReadConfirm(Params("confirm", "true"))), "invalid_params");
  EXPECT_EQ(Code(ReadConfirm(BoolParam("confirm", true))), "ok");
}

TEST(TabActionsTest, ReadWorkspaceNameBounds) {
  std::u16string name;
  EXPECT_EQ(Code(ReadWorkspaceName(EmptyParams(), &name)), "invalid_params");
  EXPECT_EQ(Code(ReadWorkspaceName(Params("name", ""), &name)),
            "invalid_params");
  EXPECT_EQ(
      Code(ReadWorkspaceName(Params("name", std::string(121, 'a')), &name)),
      "invalid_params");
  ASSERT_EQ(
      Code(ReadWorkspaceName(Params("name", std::string(120, 'a')), &name)),
      "ok");
  EXPECT_EQ(name.size(), 120u);
}

TEST(TabActionsTest, ReadOptionalIntRejectsNegativeAndWrongType) {
  std::optional<int> index;
  EXPECT_EQ(Code(ReadOptionalInt(EmptyParams(), "index", 0, &index)), "ok");
  EXPECT_FALSE(index.has_value());
  EXPECT_EQ(Code(ReadOptionalInt(Params("index", -1), "index", 0, &index)),
            "invalid_params");
  EXPECT_EQ(Code(ReadOptionalInt(Params("index", "1"), "index", 0, &index)),
            "invalid_params");
  ASSERT_EQ(Code(ReadOptionalInt(Params("index", 3), "index", 0, &index)),
            "ok");
  EXPECT_EQ(index, 3);
}

TEST(TabActionsTest, ReadOptionalUuidRejectsMalformedIds) {
  std::optional<base::Uuid> id;
  EXPECT_EQ(Code(ReadOptionalUuid(EmptyParams(), "workspaceId", &id)), "ok");
  EXPECT_FALSE(id.has_value());
  EXPECT_EQ(Code(ReadOptionalUuid(Params("workspaceId", "ws-home"),
                                  "workspaceId", &id)),
            "invalid_params");
  ASSERT_EQ(Code(ReadOptionalUuid(Params("workspaceId", kWorkspaceId),
                                  "workspaceId", &id)),
            "ok");
  EXPECT_EQ(id->AsLowercaseString(), kWorkspaceId);
}

TEST(TabActionsTest, ReadOptionalBoolRejectsWrongType) {
  bool value = false;
  EXPECT_EQ(Code(ReadOptionalBool(EmptyParams(), "hard", true, &value)), "ok");
  EXPECT_TRUE(value);
  EXPECT_EQ(
      Code(ReadOptionalBool(Params("hard", "yes"), "hard", false, &value)),
      "invalid_params");
}

TEST(TabActionsTest, ReadRequiredStringRejectsMissingAndEmpty) {
  std::string value;
  EXPECT_EQ(Code(ReadRequiredString(EmptyParams(), "tabId", &value)),
            "invalid_params");
  EXPECT_EQ(Code(ReadRequiredString(Params("tabId", ""), "tabId", &value)),
            "invalid_params");
  ASSERT_EQ(Code(ReadRequiredString(Params("tabId", "abc"), "tabId", &value)),
            "ok");
  EXPECT_EQ(value, "abc");
}

TEST(TabActionsTest, MapStoreResultUsesTheCatalogCodes) {
  using Result = tab_tree::TabTreeStore::Result;
  EXPECT_EQ(Code(MapStoreResult(Result::kOk, "the rename")), "ok");
  EXPECT_EQ(Code(MapStoreResult(Result::kNotFound, "the rename")), "not_found");
  EXPECT_EQ(Code(MapStoreResult(Result::kInvalidArgument, "the delete")),
            "conflict");
  EXPECT_EQ(Code(MapStoreResult(Result::kCancelled, "the delete")), "conflict");
  EXPECT_EQ(Code(MapStoreResult(Result::kCycle, "the move")), "conflict");
  EXPECT_EQ(Code(MapStoreResult(Result::kDatabaseError, "the rename")),
            "internal");
  EXPECT_EQ(Code(MapStoreResult(Result::kNotInitialized, "the rename")),
            "internal");
}

TEST(TabActionsTest, MissingServicesAreInternalNotNotFound) {
  EXPECT_EQ(RequireBridge(nullptr)->error_code, "internal");
  EXPECT_EQ(RequireReadyBridge(nullptr)->error_code, "internal");
  EXPECT_EQ(ResolveTab(nullptr, "abc"), nullptr);
}

TEST(TabActionsTest, TabActionsRejectMissingTabIdBeforeTouchingServices) {
  EXPECT_EQ(Close(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Activate(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Sleep(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Wake(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Reload(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Back(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Forward(nullptr, EmptyParams()).error_code, "invalid_params");
  EXPECT_EQ(Duplicate(nullptr, EmptyParams()).error_code, "invalid_params");
}

TEST(TabActionsTest, ActionsReportInternalWithoutASessionBridge) {
  ControlParams close = Params("tabId", kTabId);
  EXPECT_EQ(Close(nullptr, close).error_code, "internal");
  EXPECT_EQ(Sleep(nullptr, close).error_code, "internal");
  EXPECT_EQ(Restore(nullptr, Params("archiveId", kArchiveId), Completion())
                .error_code,
            "internal");
}

TEST(TabActionsTest, OpenValidatesParametersBeforeServices) {
  EXPECT_EQ(Open(nullptr, nullptr, nullptr,
                 Params("url", "javascript:alert(1)"))
                .error_code,
            "unsupported");
  // A valid request without services is an internal condition.
  EXPECT_EQ(
      Open(nullptr, nullptr, nullptr, Params("url", "https://example.test/"))
          .error_code,
      "internal");
}

TEST(TabActionsTest, MoveRequiresExactlyOneDestination) {
  ControlParams params = Params("tabId", kTabId);
  EXPECT_EQ(Move(nullptr, params).error_code, "invalid_params");
  params.Set("index", 0);
  params.Set("intoFolderId", kWorkspaceId);
  EXPECT_EQ(Move(nullptr, params).error_code, "invalid_params");
}

TEST(TabActionsTest, SaveRejectsTheUnsupportedFavoriteFlag) {
  ControlParams params = Params("tabId", kTabId);
  params.Set("favorite", true);
  EXPECT_EQ(Save(nullptr, params).error_code, "unsupported");
  // Without the flag the tab id is required first.
  EXPECT_EQ(Save(nullptr, EmptyParams()).error_code, "invalid_params");
}

TEST(TabActionsTest, ArchiveRequiresExactlyOneTarget) {
  ControlParams both = Params("tabId", kTabId);
  both.Set("splitId", "0123456789abcdef0123456789abcdef");
  EXPECT_EQ(Archive(nullptr, nullptr, both, Completion()).error_code,
            "invalid_params");
  EXPECT_EQ(Archive(nullptr, nullptr, EmptyParams(), Completion()).error_code,
            "invalid_params");
  // One target and no bridge is internal, not not_found.
  EXPECT_EQ(
      Archive(nullptr, nullptr, Params("tabId", kTabId), Completion())
          .error_code,
      "internal");
}

TEST(TabActionsTest, NavigateValidatesUrlAndWait) {
  ControlParams params = Params("tabId", kTabId);
  params.Set("url", "https://example.test/");
  params.Set("wait", "paint");
  EXPECT_EQ(Navigate(nullptr, params, Completion()).error_code,
            "invalid_params");
  params.Set("wait", "commit");
  EXPECT_EQ(Navigate(nullptr, params, Completion()).error_code, "internal");
}

TEST(TabActionsTest, RestoreRequiresAUuidArchiveId) {
  EXPECT_EQ(Restore(nullptr, Params("archiveId", "t8"), Completion())
                .error_code,
            "invalid_params");
}

TEST(TabActionsTest, DeleteWorkspaceRequiresConfirmAndWorkspaceId) {
  EXPECT_EQ(DeleteWorkspace(nullptr, nullptr,
                            Params("workspaceId", kWorkspaceId), Completion())
                .error_code,
            "invalid_params");
  EXPECT_EQ(
      DeleteWorkspace(nullptr, nullptr, BoolParam("confirm", true), Completion())
          .error_code,
      "invalid_params");
  ControlParams complete = BoolParam("confirm", true);
  complete.Set("workspaceId", kWorkspaceId);
  EXPECT_EQ(DeleteWorkspace(nullptr, nullptr, complete, Completion())
                .error_code,
            "internal");
}

TEST(TabActionsTest, WorkspaceActionsRequireTheirNames) {
  EXPECT_EQ(CreateWorkspace(nullptr, EmptyParams()).error_code,
            "invalid_params");
  EXPECT_EQ(RenameWorkspace(nullptr, nullptr, EmptyParams()).error_code,
            "invalid_params");
  EXPECT_EQ(ActivateWorkspace(nullptr, nullptr, nullptr, EmptyParams())
                .error_code,
            "invalid_params");
}

TEST(TabActionsTest, OkPayloadsCarryTheIdentityField) {
  ControlResult ok = Ok();
  ASSERT_TRUE(ok.ok);
  EXPECT_EQ(ok.value.FindBool("ok"), true);
  EXPECT_EQ(ok.value.size(), 1u);

  ControlResult with_id = OkWith("tabId", "abc");
  ASSERT_TRUE(with_id.ok);
  const std::string* tab_id = with_id.value.FindString("tabId");
  ASSERT_TRUE(tab_id);
  EXPECT_EQ(*tab_id, "abc");
}

}  // namespace ahoi::control::tab_actions
