// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/popup/link_peek_input.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/popup/popup_overlay_controller.h"
#include "ahoi/browser/ui/popup/popup_overlay_view.h"
#include "base/functional/bind.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "third_party/blink/public/mojom/window_features/window_features.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/page_transition_types.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/focus/focus_manager.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ahoi::popup_ui {

// Peek repeats the intercepted request (Crest 02b7f9d6) and takes plain
// target=_blank clicks of saved pages (Crest 351237e3). The embedded server
// records what the previewed site receives.
class AhoiLinkPeekRequestBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_https_test_server().RegisterRequestMonitor(base::BindRepeating(
        &AhoiLinkPeekRequestBrowserTest::OnRequest, base::Unretained(this)));
    ASSERT_TRUE(embedded_https_test_server().Start());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), SourceUrl()));
  }

  PopupOverlayController* controller() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->ahoi_popup_overlay_controller();
  }
  content::WebContents* source() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  GURL SourceUrl() {
    return embedded_https_test_server().GetURL("a.com", "/title1.html?q=1");
  }
  GURL TargetUrl() {
    return embedded_https_test_server().GetURL("b.com", "/echo?peek");
  }

  // Shows `request` as Peek and returns once the previewed site answered.
  void ShowPeekAndWait(const popup::PeekRequest& request) {
    ASSERT_TRUE(controller()->ShowPeek(source(), request));
    content::WebContents* const peek =
        controller()->popup_contents_for_testing();
    ASSERT_TRUE(peek);
    EXPECT_TRUE(content::WaitForLoadStop(peek));
    EXPECT_EQ(TargetUrl(), peek->GetLastCommittedURL());
  }

  void ShowGuardedPeek() {
    ASSERT_NO_FATAL_FAILURE(ShowPeekAndWait(popup::PeekRequest(TargetUrl())));
    content::WebContents* const peek = controller()->popup_contents_for_testing();
    ASSERT_TRUE(content::ExecJs(peek, R"JS(
      window.fixtureDraft = 'keep this preview';
      window.onbeforeunload = e => { e.preventDefault(); e.returnValue = ''; };
    )JS"));
    content::PrepContentsForBeforeUnloadTest(peek);
  }

  std::optional<std::string> ReceivedHeader(const std::string& name) {
    base::AutoLock lock(lock_);
    EXPECT_TRUE(peek_request_seen_);
    const auto it = peek_headers_.find(name);
    return it == peek_headers_.end() ? std::nullopt
                                     : std::optional<std::string>(it->second);
  }

  void SaveSourceTab() {
    SessionBridge* const bridge =
        SessionBridgeFactory::GetForProfile(browser()->GetProfile());
    ASSERT_TRUE(bridge);
    tabs::TabInterface* const tab =
        browser()->GetTabStripModel()->GetActiveTab();
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return bridge->SaveTabAtWorkspaceRoot(browser(), tab).has_value();
    }));
    ASSERT_TRUE(controller()->IsSavedPage(source()));
  }

  void SetAutoPeek(bool enabled) {
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        popup::kAutoPeekFromSavedPagesPref, enabled);
  }

  // What Chromium hands the browser for a target=_blank link without an
  // opener, before content starts loading it.
  content::WebContents* AddNewForegroundWindow(
      const GURL& url,
      content::WebContents** added,
      const blink::mojom::WindowFeatures& features =
          blink::mojom::WindowFeatures()) {
    std::unique_ptr<content::WebContents> window =
        content::WebContents::Create(
            content::WebContents::CreateParams(browser()->GetProfile()));
    *added = window.get();
    bool was_blocked = false;
    content::WebContents* const result =
        source()->GetDelegate()->AddNewContents(
            source(), std::move(window), url,
            WindowOpenDisposition::kNewForegroundTab, features,
            /*user_gesture=*/true, &was_blocked);
    EXPECT_FALSE(was_blocked);
    return result;
  }

 private:
  void OnRequest(const net::test_server::HttpRequest& request) {
    if (request.relative_url != "/echo?peek") {
      return;
    }
    base::AutoLock lock(lock_);
    peek_request_seen_ = true;
    peek_headers_ = request.headers;
  }

  base::Lock lock_;
  bool peek_request_seen_ = false;
  net::test_server::HttpRequest::HeaderMap peek_headers_;
};

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       NoReferrerPolicyOfThePageIsKept) {
  popup::PeekRequest request(TargetUrl());
  request.referrer =
      content::Referrer(SourceUrl(), network::mojom::ReferrerPolicy::kNever);
  request.initiator_origin = url::Origin::Create(SourceUrl());
  ShowPeekAndWait(request);
  EXPECT_EQ(std::nullopt, ReceivedHeader("Referer"));
  EXPECT_EQ("cross-site", ReceivedHeader("Sec-Fetch-Site"));
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       DefaultPolicySendsOnlyTheOrigin) {
  popup::PeekRequest request(TargetUrl());
  request.referrer = content::Referrer(
      SourceUrl(),
      network::mojom::ReferrerPolicy::kStrictOriginWhenCrossOrigin);
  request.initiator_origin = url::Origin::Create(SourceUrl());
  ShowPeekAndWait(request);
  EXPECT_EQ(SourceUrl().DeprecatedGetOriginAsURL().spec(),
            ReceivedHeader("Referer"));
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       InitiatorIsTheClickedFrameNotTheMainFrame) {
  // A link inside a b.com iframe of the a.com page: the preview's initiator
  // is the iframe's origin, so b.com sees a same-origin request.
  popup::PeekRequest request(TargetUrl());
  request.initiator_origin = url::Origin::Create(TargetUrl());
  ShowPeekAndWait(request);
  EXPECT_EQ("same-origin", ReceivedHeader("Sec-Fetch-Site"));
  EXPECT_EQ(std::nullopt, ReceivedHeader("Referer"));
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       TypedPeekLooksLikeTheOmnibox) {
  ShowPeekAndWait(popup::PeekRequest::ForTypedUrl(TargetUrl(), false));
  EXPECT_EQ(std::nullopt, ReceivedHeader("Referer"));
  EXPECT_EQ("none", ReceivedHeader("Sec-Fetch-Site"));
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       PlainBlankClickOfSavedPageAdoptsTheNewWindow) {
  SaveSourceTab();
  SetAutoPeek(true);
  content::WebContents* added = nullptr;
  content::WebContents* const result =
      AddNewForegroundWindow(TargetUrl(), &added);
  EXPECT_EQ(added, result);
  EXPECT_TRUE(controller()->IsShowing());
  EXPECT_EQ(added, controller()->popup_contents_for_testing());
  EXPECT_EQ(1, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       ModifierClickOfSavedPageStaysATab) {
  SaveSourceTab();
  SetAutoPeek(true);
  blink::WebMouseEvent click(
      blink::WebInputEvent::Type::kMouseDown,
      blink::WebInputEvent::kMetaKey | blink::WebInputEvent::kShiftKey,
      blink::WebInputEvent::GetStaticTimeStampForTests());
  click.button = blink::WebPointerProperties::Button::kLeft;
  ASSERT_TRUE(popup::LinkPeekInputTracker::FromWebContents(source()));
  popup::LinkPeekInputTracker::FromWebContents(source())
      ->DidGetUserInteraction(click);
  content::WebContents* added = nullptr;
  AddNewForegroundWindow(TargetUrl(), &added);
  EXPECT_FALSE(controller()->IsShowing());
  EXPECT_EQ(2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       BlankClicksStayTabsWithoutTheOption) {
  SaveSourceTab();
  SetAutoPeek(false);
  content::WebContents* added = nullptr;
  AddNewForegroundWindow(TargetUrl(), &added);
  EXPECT_FALSE(controller()->IsShowing());
  EXPECT_EQ(2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       BlankClicksOfTemporaryPagesAndSameSiteStayTabs) {
  SetAutoPeek(true);
  content::WebContents* added = nullptr;
  AddNewForegroundWindow(TargetUrl(), &added);
  EXPECT_FALSE(controller()->IsShowing()) << "temporary page";
  EXPECT_EQ(2, browser()->GetTabStripModel()->count());

  browser()->GetTabStripModel()->ActivateTabAt(0);
  SaveSourceTab();
  AddNewForegroundWindow(
      embedded_https_test_server().GetURL("a.com", "/echo?same"), &added);
  EXPECT_FALSE(controller()->IsShowing()) << "same site";
  EXPECT_EQ(3, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       BlankClickToASignInPageStaysATab) {
  // The overlay would hand a sign-in page to a popup window right after its
  // commit; the link keeps the tab Chromium opens for it.
  SaveSourceTab();
  SetAutoPeek(true);
  content::WebContents* added = nullptr;
  AddNewForegroundWindow(
      embedded_https_test_server().GetURL("b.com", "/login"), &added);
  EXPECT_FALSE(controller()->IsShowing());
  EXPECT_EQ(nullptr, controller()->popup_contents_for_testing());
  EXPECT_EQ(2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       PopupTurnedIntoATabStaysATab) {
  // macOS browser fullscreen hands window.open(url, "x", "popup") over as a
  // foreground tab; its features keep it out of auto-Peek.
  SaveSourceTab();
  SetAutoPeek(true);
  blink::mojom::WindowFeatures features;
  features.is_popup = true;
  content::WebContents* added = nullptr;
  AddNewForegroundWindow(TargetUrl(), &added, features);
  EXPECT_FALSE(controller()->IsShowing());
  EXPECT_EQ(2, browser()->GetTabStripModel()->count());
}

// PEEK-1: shortcuts and button state belong to the detached preview, never
// to the active source tab underneath it, including a disabled Back action.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       NavigationControlsStayOnThePreview) {
  content::WebContents* const opener = source();
  ASSERT_NO_FATAL_FAILURE(ShowPeekAndWait(popup::PeekRequest(TargetUrl())));
  content::WebContents* const peek = controller()->popup_contents_for_testing();
  PopupOverlayView* const view = controller()->popup_view_for_testing();
  ASSERT_TRUE(view);
  ASSERT_TRUE(view->GetFocusManager());
  EXPECT_FALSE(view->back_button_for_testing()->GetEnabled());
  EXPECT_FALSE(view->forward_button_for_testing()->GetEnabled());
  EXPECT_TRUE(view->reload_button_for_testing()->GetEnabled());
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_4, ui::EF_COMMAND_DOWN)));
  EXPECT_EQ(TargetUrl(), peek->GetLastCommittedURL());
  EXPECT_EQ(SourceUrl(), opener->GetLastCommittedURL());

  // This first same-document entry must enable a previously disabled Back.
  ASSERT_TRUE(content::ExecJs(peek, "history.pushState({}, '', '#peek')"));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return view->back_button_for_testing()->GetEnabled(); }));
  content::TestNavigationObserver same_document_back(peek);
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_4, ui::EF_COMMAND_DOWN)));
  same_document_back.Wait();
  EXPECT_TRUE(view->forward_button_for_testing()->GetEnabled());

  const GURL next = embedded_https_test_server().GetURL("b.com", "/title2.html");
  content::NavigationController::LoadURLParams load(next);
  peek->GetController().LoadURLWithParams(load);
  ASSERT_TRUE(content::WaitForLoadStop(peek));
  ASSERT_EQ(next, peek->GetLastCommittedURL());
  EXPECT_TRUE(view->back_button_for_testing()->GetEnabled());
  EXPECT_FALSE(view->forward_button_for_testing()->GetEnabled());

  content::TestNavigationObserver back(peek);
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_4, ui::EF_COMMAND_DOWN)));
  back.Wait();
  EXPECT_EQ(TargetUrl(), peek->GetLastCommittedURL());
  EXPECT_TRUE(view->forward_button_for_testing()->GetEnabled());

  content::TestNavigationObserver forward(peek);
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_6, ui::EF_COMMAND_DOWN)));
  forward.Wait();
  EXPECT_EQ(next, peek->GetLastCommittedURL());
  EXPECT_FALSE(view->forward_button_for_testing()->GetEnabled());

  content::TestNavigationObserver reload(peek);
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_R, ui::EF_COMMAND_DOWN)));
  reload.Wait();
  EXPECT_EQ(peek, controller()->popup_contents_for_testing());
  EXPECT_EQ(SourceUrl(), opener->GetLastCommittedURL());
  EXPECT_EQ(1, browser()->GetTabStripModel()->count());
}

// PEEK-4: ClosePage alone used to skip the renderer's beforeunload entirely.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       CancelBeforeUnloadKeepsPreviewAndAllowsRetry) {
  ASSERT_NO_FATAL_FAILURE(ShowGuardedPeek());
  content::WebContents* const peek = controller()->popup_contents_for_testing();
  PopupOverlayView* const view = controller()->popup_view_for_testing();
  ASSERT_TRUE(view);
  ASSERT_TRUE(view->GetFocusManager());
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE)));
  auto* dialog = ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(dialog);
  dialog->view()->CancelAppModalDialog();
  EXPECT_EQ("keep this preview", content::EvalJs(peek, "window.fixtureDraft"));
  EXPECT_EQ(peek, controller()->popup_contents_for_testing());
  EXPECT_TRUE(view->GetVisible());

  ASSERT_TRUE(content::ExecJs(peek, "window.onbeforeunload = null"));
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE)));
  EXPECT_TRUE(base::test::RunUntil([&]() { return !controller()->IsShowing(); }));
  EXPECT_EQ(1, browser()->GetTabStripModel()->count());
}

// PEEK-2/-4: hiding the source must not leave the old preview over a new tab,
// and cancelling its native close must return to the same source and draft.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       SourceChangeHidesPreviewAndCancelReturnsToItsSource) {
  content::WebContents* const opener = source();
  ASSERT_NO_FATAL_FAILURE(ShowGuardedPeek());
  content::WebContents* const peek = controller()->popup_contents_for_testing();
  auto other = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  content::WebContents* const other_identity = other.get();
  browser()->GetTabStripModel()->AddWebContents(
      std::move(other), TabStripModel::kNoTab, ui::PAGE_TRANSITION_TYPED,
      AddTabTypes::ADD_ACTIVE);
  EXPECT_EQ(other_identity, source());
  ASSERT_TRUE(controller()->popup_view_for_testing());
  EXPECT_FALSE(controller()->popup_view_for_testing()->GetVisible());
  auto* dialog = ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(dialog);
  dialog->view()->CancelAppModalDialog();
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return source() == opener && controller()->popup_view_for_testing() &&
           controller()->popup_view_for_testing()->GetVisible();
  }));
  EXPECT_EQ(peek, controller()->popup_contents_for_testing());
  EXPECT_EQ("keep this preview", content::EvalJs(peek, "window.fixtureDraft"));
  ASSERT_TRUE(content::ExecJs(peek, "window.onbeforeunload = null"));
}

// A clean source can close while the detached preview's BeforeUnload dialog
// is already open. Its native fallback must survive the subsequent Cancel ACK.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       SourceCloseDuringBeforeUnloadKeepsDraftReachable) {
  content::WebContents* const opener = source();
  ASSERT_NO_FATAL_FAILURE(ShowGuardedPeek());
  content::WebContents* const peek = controller()->popup_contents_for_testing();
  auto other = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  TabStripModel* const model = browser()->GetTabStripModel();
  model->AddWebContents(std::move(other), TabStripModel::kNoTab,
                        ui::PAGE_TRANSITION_TYPED, AddTabTypes::ADD_ACTIVE);
  auto* dialog = ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(dialog);
  const auto dialog_identity = dialog->GetWeakPtr();
  const int opener_index = model->GetIndexOfWebContents(opener);
  ASSERT_NE(TabStripModel::kNoTab, opener_index);
  model->CloseWebContentsAt(opener_index, TabCloseTypes::CLOSE_NONE);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !controller()->OwnsContents(peek) &&
           model->GetIndexOfWebContents(peek) != TabStripModel::kNoTab;
  }));
  ASSERT_TRUE(dialog_identity);
  dialog_identity->view()->CancelAppModalDialog();
  EXPECT_EQ(peek, source());
  EXPECT_EQ("keep this preview", content::EvalJs(peek, "window.fixtureDraft"));
  EXPECT_FALSE(controller()->IsShowing());
  ASSERT_TRUE(content::ExecJs(peek, "window.onbeforeunload = null"));
}

// "Link im Split öffnen": the link loads once, with the request its page
// sent, as a second pane beside that page. No preview opens.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       OpenInSplitAddsAPaneBesideThePage) {
  content::WebContents* const opener = source();
  TabStripModel* const model = browser()->GetTabStripModel();
  const int tabs_before = model->count();
  ASSERT_TRUE(controller()->CanOpenInSplit(opener, TargetUrl()));
  EXPECT_FALSE(controller()->CanOpenInSplit(opener, GURL("chrome://version")));

  popup::PeekRequest request(TargetUrl());
  request.referrer =
      content::Referrer(SourceUrl(), network::mojom::ReferrerPolicy::kNever);
  ASSERT_TRUE(controller()->OpenInSplit(opener, request));

  EXPECT_FALSE(controller()->IsShowing());
  ASSERT_EQ(tabs_before + 1, model->count());
  content::WebContents* const pane = source();
  ASSERT_NE(opener, pane);
  EXPECT_TRUE(content::WaitForLoadStop(pane));
  EXPECT_EQ(TargetUrl(), pane->GetLastCommittedURL());
  EXPECT_EQ(SourceUrl(), opener->GetLastCommittedURL());
  tabs::TabInterface* const opener_tab =
      tabs::TabInterface::GetFromContents(opener);
  tabs::TabInterface* const pane_tab =
      tabs::TabInterface::GetFromContents(pane);
  ASSERT_TRUE(opener_tab->IsSplit());
  EXPECT_EQ(opener_tab->GetSplit(), pane_tab->GetSplit());
  EXPECT_EQ(std::nullopt, ReceivedHeader("Referer"));
}

// Patch 0061 hands an Option+Shift-click over like a Shift-click; the page's
// last input turns it into a split.
IN_PROC_BROWSER_TEST_F(AhoiLinkPeekRequestBrowserTest,
                       OptionShiftClickOpensASplitInsteadOfAPreview) {
  content::WebContents* const opener = source();
  blink::WebMouseEvent click(
      blink::WebInputEvent::Type::kMouseDown,
      blink::WebInputEvent::kAltKey | blink::WebInputEvent::kShiftKey,
      blink::WebInputEvent::GetStaticTimeStampForTests());
  click.button = blink::WebPointerProperties::Button::kLeft;
  popup::LinkPeekInputTracker::Track(opener);
  popup::LinkPeekInputTracker::FromWebContents(opener)->DidGetUserInteraction(
      click);

  content::OpenURLParams params(
      TargetUrl(), content::Referrer(), WindowOpenDisposition::kNewWindow,
      ui::PAGE_TRANSITION_LINK, /*is_renderer_initiated=*/true);
  ASSERT_TRUE(popup::PeekLink(opener,
                              popup::PeekRequest::FromOpenURLParams(params)));

  EXPECT_FALSE(controller()->IsShowing());
  content::WebContents* const pane = source();
  ASSERT_NE(opener, pane);
  EXPECT_TRUE(content::WaitForLoadStop(pane));
  EXPECT_EQ(TargetUrl(), pane->GetLastCommittedURL());
  EXPECT_TRUE(tabs::TabInterface::GetFromContents(opener)->IsSplit());
}

}  // namespace ahoi::popup_ui
