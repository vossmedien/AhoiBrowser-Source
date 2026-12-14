// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/quick_window.h"

#include "ahoi/browser/navigation/link_routing_dispatch.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/session/website_session_context.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/window_feature_controller/window_feature_controller.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"
#include "url/gurl.h"

namespace ahoi::quick_window {
namespace {

// Use the real window-modal disclosure, never bypass the user's decision.
bool AnswerSessionChange(BrowserWindowInterface* window, bool accept) {
  views::DialogDelegate* dialog = nullptr;
  const bool found = base::test::RunUntil([&] {
    for (const auto& widget : views::Widget::GetAllOwnedWidgets(
             BrowserView::GetBrowserViewForBrowser(window)
                 ->GetWidget()->GetNativeView())) {
      const auto title = widget->widget_delegate()->GetWindowTitle();
      if (widget->IsVisible() &&
          (title == u"Reopen in a different website session?" ||
           title == u"In anderer Website-Sitzung neu öffnen?" ||
           title == u"Open in a normal tab?" ||
           title == u"Im normalen Tab öffnen?")) {
        dialog = widget->widget_delegate()->AsDialogDelegate();
        return dialog != nullptr;
      }
    }
    return false;
  });
  if (!found) {
    return false;
  }
  if (accept) {
    dialog->AcceptDialog();
  } else {
    dialog->CancelDialog();
  }
  return true;
}

class QuickWindowBrowserTest : public InProcessBrowserTest {};

IN_PROC_BROWSER_TEST_F(QuickWindowBrowserTest,
                       CreatesEphemeralPopupWithSharedRegularProfile) {
  Profile* const profile = browser()->GetProfile();
  TabStripModel* const normal_tabs = browser()->GetTabStripModel();
  content::WebContents* const original_contents =
      normal_tabs->GetActiveWebContents();
  const int original_tab_count = normal_tabs->count();
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  ASSERT_TRUE(bridge->is_operational());
  base::RunLoop bridge_ready;
  bridge->RunWhenReadyForTesting(bridge_ready.QuitClosure());
  bridge_ready.Run();
  ASSERT_TRUE(bridge->is_ready());
  ASSERT_EQ(original_contents,
            bridge->FindWebContentsForTab(
                bridge->FindTabByWebContents(original_contents)));
  const size_t original_tracked_windows = bridge->tracked_window_count();
  const size_t original_tracked_tabs = bridge->tracked_tab_count();

  const gfx::Rect anchor_bounds = browser()->GetWindow()->GetBounds();
  BrowserWindowInterface* const quick_browser =
      CreateAndShowQuickWindow(profile, anchor_bounds);
  ASSERT_TRUE(quick_browser);
  EXPECT_EQ(BrowserWindowInterface::TYPE_POPUP, quick_browser->GetType());
  EXPECT_EQ(profile, quick_browser->GetProfile());
  EXPECT_TRUE(quick_browser->GetProfile()->IsRegularProfile());
  EXPECT_FALSE(quick_browser->GetProfile()->IsOffTheRecord());
  const BrowserInitState* const init_state =
      BrowserInitState::From(quick_browser);
  const WindowFeatureController* const feature_controller =
      WindowFeatureController::From(quick_browser);
  ASSERT_TRUE(init_state);
  ASSERT_TRUE(feature_controller);
  EXPECT_TRUE(feature_controller->IsTrustedSource());
  EXPECT_TRUE(init_state->omit_from_session_restore());
  EXPECT_FALSE(init_state->should_trigger_session_restore());
  EXPECT_EQ(CalculateQuickWindowBounds(anchor_bounds),
            init_state->create_params().initial_bounds);
  EXPECT_EQ(BrowserWindowCreateParams::ValueSpecified::kSpecified,
            init_state->create_params().initial_origin_specified);
  EXPECT_EQ(1, quick_browser->GetTabStripModel()->count());
  EXPECT_EQ(original_tracked_windows, bridge->tracked_window_count());
  EXPECT_EQ(original_tracked_tabs, bridge->tracked_tab_count());

  CloseBrowserSynchronously(quick_browser);
  EXPECT_EQ(original_tab_count, normal_tabs->count());
  EXPECT_EQ(original_contents, normal_tabs->GetActiveWebContents());
  EXPECT_EQ(original_tracked_windows, bridge->tracked_window_count());
  EXPECT_EQ(original_tracked_tabs, bridge->tracked_tab_count());
  EXPECT_EQ(normal_tabs, bridge->FindTabStripModelForTab(
                             bridge->FindTabByWebContents(original_contents)));
}

IN_PROC_BROWSER_TEST_F(QuickWindowBrowserTest,
                       MovesExactPageIntoNormalWindowAndClosesPopup) {
  Profile* const profile = browser()->GetProfile();
  TabStripModel* const normal_tabs = browser()->GetTabStripModel();
  content::WebContents* const original_contents =
      normal_tabs->GetActiveWebContents();
  const int original_tab_count = normal_tabs->count();
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  ASSERT_TRUE(bridge->is_operational());
  base::RunLoop bridge_ready;
  bridge->RunWhenReadyForTesting(bridge_ready.QuitClosure());
  bridge_ready.Run();
  ASSERT_TRUE(bridge->is_ready());
  const size_t original_tracked_tabs = bridge->tracked_tab_count();

  BrowserWindowInterface* const quick_browser =
      CreateAndShowQuickWindow(profile, browser()->GetWindow()->GetBounds());
  ASSERT_TRUE(quick_browser);
  const GURL transfer_url(
      "data:text/html,<title>Ahoi%20Quick%20Window</title>transfer-state");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(quick_browser, transfer_url));
  content::WebContents* const moved_contents =
      quick_browser->GetTabStripModel()->GetActiveWebContents();
  tabs::TabInterface* const moved_tab =
      quick_browser->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(moved_contents);
  ASSERT_TRUE(moved_tab);
  EXPECT_EQ(nullptr, bridge->FindTabByWebContents(moved_contents));

  ui_test_utils::BrowserDestroyedObserver popup_closed(quick_browser);
  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick_browser));
  popup_closed.Wait();

  EXPECT_EQ(original_tab_count + 1, normal_tabs->count());
  EXPECT_NE(TabStripModel::kNoTab,
            normal_tabs->GetIndexOfWebContents(original_contents));
  EXPECT_EQ(moved_contents, normal_tabs->GetActiveWebContents());
  EXPECT_EQ(transfer_url, moved_contents->GetLastCommittedURL());
  EXPECT_EQ(moved_tab, bridge->FindTabByWebContents(moved_contents));
  EXPECT_EQ(normal_tabs, bridge->FindTabStripModelForTab(moved_tab));
  EXPECT_EQ(original_tracked_tabs + 1, bridge->tracked_tab_count());
}

// #95: without website sessions (the shipped state) the binding store has no
// root. "Link in anderem Workspace öffnen" into a main-Profile Workspace must
// still open a Quick Window with the Profile's session, not the chooser.
IN_PROC_BROWSER_TEST_F(QuickWindowBrowserTest,
                       LinkIntoMainWorkspaceOpensWithoutWebsiteSessions) {
  ASSERT_TRUE(embedded_test_server()->Start());
  Profile* const profile = browser()->GetProfile();
  ASSERT_FALSE(session::ShouldUseWorkspaceWebsiteSessions(profile->GetPrefs()));
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  base::RunLoop bridge_ready;
  bridge->RunWhenReadyForTesting(bridge_ready.QuitClosure());
  bridge_ready.Run();
  const std::optional<base::Uuid> galley =
      bridge->CreateWorkspace(u"Kombüse", u"K", std::nullopt,
                              /*own_website_sessions=*/false);
  ASSERT_TRUE(galley.has_value());

  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ui_test_utils::BrowserCreatedObserver opened;
  navigation::OpenLinkInWorkspaceQuickWindow(url, *galley, browser());
  BrowserWindowInterface* const quick_browser = opened.Wait();
  ASSERT_TRUE(quick_browser);
  EXPECT_EQ(BrowserWindowInterface::TYPE_POPUP, quick_browser->GetType());
  EXPECT_EQ(profile, quick_browser->GetProfile());
  content::WebContents* const contents =
      quick_browser->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(contents);
  EXPECT_EQ(url, contents->GetVisibleURL());
  // No website-session root was written on the way.
  EXPECT_FALSE(session::ShouldUseWorkspaceWebsiteSessions(profile->GetPrefs()));
}

class QuickWindowWebsiteSessionBrowserTest : public InProcessBrowserTest {
 public:
  QuickWindowWebsiteSessionBrowserTest() {
    features_.InitAndEnableFeature(session::kAhoiWorkspaceWebsiteSessions);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Handoff 011 S7: a shared-session Quick Window page is reopened, not moved,
// when the target window shows a Workspace with its own website sessions.
IN_PROC_BROWSER_TEST_F(QuickWindowWebsiteSessionBrowserTest,
                       ReopensInsteadOfMovingIntoOwnWebsiteSessionWorkspace) {
  Profile* const profile = browser()->GetProfile();
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  base::RunLoop bridge_ready;
  bridge->RunWhenReadyForTesting(bridge_ready.QuitClosure());
  bridge_ready.Run();
  const std::optional<base::Uuid> own_sessions =
      bridge->CreateWorkspace(u"Kunde", u"K", std::nullopt,
                              /*own_website_sessions=*/true);
  ASSERT_TRUE(own_sessions.has_value());
  ASSERT_TRUE(bridge->HasOwnWebsiteSessions(*own_sessions));
  ASSERT_TRUE(bridge->SetActiveWorkspaceForWindow(
      browser(), *own_sessions, WorkspaceActivationSource::kKeyboard));

  BrowserWindowInterface* const quick_browser =
      CreateAndShowQuickWindow(profile, browser()->GetWindow()->GetBounds());
  ASSERT_TRUE(quick_browser);
  const GURL url("data:text/html,<title>Reopen</title>reopen-state");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(quick_browser, url));
  content::WebContents* const quick_contents =
      quick_browser->GetTabStripModel()->GetActiveWebContents();

  ui_test_utils::BrowserDestroyedObserver popup_closed(quick_browser);
  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick_browser));
  ASSERT_TRUE(AnswerSessionChange(quick_browser, true));
  popup_closed.Wait();

  TabStripModel* const normal_tabs = browser()->GetTabStripModel();
  content::WebContents* const reopened = normal_tabs->GetActiveWebContents();
  ASSERT_TRUE(reopened);
  EXPECT_NE(quick_contents, reopened);
  EXPECT_EQ(url, reopened->GetVisibleURL());
  tabs::TabInterface* const tab = normal_tabs->GetActiveTab();
  EXPECT_EQ(bridge->GetWorkspaceForTab(tab), *own_sessions);
}

// Handoff 146 #6: while `beforeunload` keeps the reopened Quick Window page
// open, repeating the adoption must not open it a second time.
IN_PROC_BROWSER_TEST_F(QuickWindowWebsiteSessionBrowserTest,
                       RepeatedAdoptionDoesNotReopenTwice) {
  Profile* const profile = browser()->GetProfile();
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  base::RunLoop bridge_ready;
  bridge->RunWhenReadyForTesting(bridge_ready.QuitClosure());
  bridge_ready.Run();
  const std::optional<base::Uuid> own_sessions =
      bridge->CreateWorkspace(u"Kunde", u"K", std::nullopt,
                              /*own_website_sessions=*/true);
  ASSERT_TRUE(own_sessions.has_value());
  ASSERT_TRUE(bridge->SetActiveWorkspaceForWindow(
      browser(), *own_sessions, WorkspaceActivationSource::kKeyboard));

  BrowserWindowInterface* const quick_browser =
      CreateAndShowQuickWindow(profile, browser()->GetWindow()->GetBounds());
  ASSERT_TRUE(quick_browser);
  const GURL url(
      "data:text/html,<script>onbeforeunload=e=>{e.preventDefault();"
      "return 'x'}</script>guarded");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(quick_browser, url));
  content::PrepContentsForBeforeUnloadTest(
      quick_browser->GetTabStripModel()->GetActiveWebContents());
  TabStripModel* const normal_tabs = browser()->GetTabStripModel();
  const int before = normal_tabs->count();

  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick_browser));
  ASSERT_TRUE(AnswerSessionChange(quick_browser, true));
  javascript_dialogs::AppModalDialogController* const dialog =
      ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(dialog);
  EXPECT_FALSE(CanMoveActiveTabToNormalWindow(quick_browser));
  EXPECT_FALSE(MoveActiveTabToNormalWindow(quick_browser));
  EXPECT_EQ(before + 1, normal_tabs->count());

  ui_test_utils::BrowserDestroyedObserver popup_closed(quick_browser);
  dialog->view()->AcceptAppModalDialog();
  popup_closed.Wait();
  EXPECT_EQ(before + 1, normal_tabs->count());
}

IN_PROC_BROWSER_TEST_F(QuickWindowWebsiteSessionBrowserTest,
                       VetoRetryKeepsOneDestinationInItsOwnSession) {
  ASSERT_TRUE(embedded_test_server()->Start());
  Profile* profile = browser()->GetProfile();
  auto* bridge = SessionBridgeFactory::GetForProfile(profile);
  ASSERT_TRUE(bridge);
  base::RunLoop ready;
  bridge->RunWhenReadyForTesting(ready.QuitClosure());
  ready.Run();
  const auto workspace = bridge->CreateWorkspace(
      u"Own session", u"O", std::nullopt, true);
  ASSERT_TRUE(workspace);
  ASSERT_TRUE(bridge->SetActiveWorkspaceForWindow(
      browser(), *workspace, WorkspaceActivationSource::kKeyboard));
  auto* quick = CreateAndShowQuickWindow(
      profile, browser()->GetWindow()->GetBounds());
  ASSERT_TRUE(quick);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      quick, embedded_test_server()->GetURL("/title1.html")));
  auto* source = quick->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(source,
      "document.cookie='quick_probe=shared; path=/';"
      "window.draft='keep';onbeforeunload=e=>{e.preventDefault();return 'x'}"));
  content::PrepContentsForBeforeUnloadTest(source);
  auto* tabs = browser()->GetTabStripModel();
  const int before = tabs->count();
  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick));
  EXPECT_FALSE(CanMoveActiveTabToNormalWindow(quick));
  EXPECT_EQ(before, tabs->count());
  ASSERT_TRUE(AnswerSessionChange(quick, true));
  auto* first_dialog = ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(first_dialog);
  first_dialog->view()->CancelAppModalDialog();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return CanMoveActiveTabToNormalWindow(quick); }));
  ASSERT_EQ(before + 1, tabs->count());
  auto* destination = tabs->GetActiveWebContents();
  ASSERT_TRUE(destination);
  ASSERT_NE(source, destination);
  ASSERT_TRUE(content::WaitForLoadStop(destination));
  EXPECT_EQ("keep", content::EvalJs(source, "window.draft"));
  EXPECT_EQ("quick_probe=shared", content::EvalJs(source, "document.cookie"));
  EXPECT_EQ("", content::EvalJs(destination, "document.cookie"));
  EXPECT_EQ(bridge->GetWebsiteSessionBindingForWindow(browser()),
            session::WebsiteSessionBindingForWebContents(profile, destination));
  EXPECT_NE(session::WebsiteSessionBindingForWebContents(profile, source),
            session::WebsiteSessionBindingForWebContents(profile, destination));
  ui_test_utils::BrowserDestroyedObserver closed(quick);
  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick));
  auto* second_dialog = ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(second_dialog);
  EXPECT_EQ(before + 1, tabs->count());
  EXPECT_EQ(destination, tabs->GetActiveWebContents());
  second_dialog->view()->AcceptAppModalDialog();
  closed.Wait();
  EXPECT_EQ(before + 1, tabs->count());
}

IN_PROC_BROWSER_TEST_F(QuickWindowWebsiteSessionBrowserTest,
                       CancelDisclosureDoesNotOpenOrCloseAnything) {
  auto* bridge = SessionBridgeFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(bridge);
  base::RunLoop ready;
  bridge->RunWhenReadyForTesting(ready.QuitClosure());
  ready.Run();
  const auto workspace = bridge->CreateWorkspace(
      u"Own session", u"O", std::nullopt, true);
  ASSERT_TRUE(workspace);
  ASSERT_TRUE(bridge->SetActiveWorkspaceForWindow(
      browser(), *workspace, WorkspaceActivationSource::kKeyboard));
  auto* quick = CreateAndShowQuickWindow(
      browser()->GetProfile(), browser()->GetWindow()->GetBounds());
  ASSERT_TRUE(quick);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      quick, GURL("data:text/html,source-kept")));
  auto* source = quick->GetTabStripModel()->GetActiveWebContents();
  const int before = browser()->GetTabStripModel()->count();
  ASSERT_TRUE(MoveActiveTabToNormalWindow(quick));
  ASSERT_TRUE(AnswerSessionChange(quick, false));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return CanMoveActiveTabToNormalWindow(quick); }));
  EXPECT_EQ(before, browser()->GetTabStripModel()->count());
  EXPECT_EQ(source, quick->GetTabStripModel()->GetActiveWebContents());
  CloseBrowserSynchronously(quick);
}

IN_PROC_BROWSER_TEST_F(QuickWindowWebsiteSessionBrowserTest,
                       RepeatedExternalTriggerWhileChoosingOpensNoCopies) {
  auto* bridge = SessionBridgeFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(bridge);
  base::RunLoop ready;
  bridge->RunWhenReadyForTesting(ready.QuitClosure());
  ready.Run();
  const auto workspace = bridge->CreateWorkspace(
      u"Own session", u"O", std::nullopt, true);
  ASSERT_TRUE(workspace);
  navigation::RoutingSettings settings;
  settings.default_route.target_workspace_id = *workspace;
  settings.default_route.mode = navigation::LinkOpenMode::kQuickWindow;
  ASSERT_TRUE(navigation::WriteRoutingSettings(
      browser()->GetProfile()->GetPrefs(), settings));
  int fallbacks = 0;
  auto fallback = base::BindRepeating(
      [](int* calls, std::vector<GURL>) { ++*calls; }, &fallbacks);
  const GURL url("https://quick-fixture.invalid/page");
  const int before = browser()->GetTabStripModel()->count();
  ASSERT_TRUE(navigation::RouteExternalUrls({url, url}, fallback));
  ASSERT_TRUE(navigation::RouteExternalUrls({url}, fallback));
  EXPECT_EQ(before, browser()->GetTabStripModel()->count());
  ASSERT_TRUE(AnswerSessionChange(browser(), false));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(before, browser()->GetTabStripModel()->count());
  EXPECT_EQ(0, fallbacks);
  EXPECT_EQ(settings, navigation::ReadRoutingSettings(
                          *browser()->GetProfile()->GetPrefs()));
}

}  // namespace
}  // namespace ahoi::quick_window
