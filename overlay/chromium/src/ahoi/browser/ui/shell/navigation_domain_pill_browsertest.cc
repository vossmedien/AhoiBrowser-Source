// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #106 phase 2: the domain pill that replaces the navigation notch
// shows the active page's lock or warning and registrable domain ("Nicht
// sicher" on every http:// page, 22 Nov), and a click focuses the address
// field.

#include "ahoi/browser/ui/appearance/appearance_policy.h"
#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/shell/navigation_page_identity.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/hit_test.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace {

using Security = ahoi::NavigationPageIdentity::Security;

}  // namespace

class AhoiNavigationDomainPillBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_server_.ServeFilesFromDirectory(
        GetChromeTestDataDir());
    ASSERT_TRUE(https_server_.Start());
  }

  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  ahoi::NavigationDomainPillView* pill() {
    for (views::View* child : browser_view()->children()) {
      if (auto* found =
              views::AsViewClass<ahoi::NavigationDomainPillView>(child)) {
        return found;
      }
    }
    return nullptr;
  }

  bool ShowsIdentity(std::u16string_view domain, Security security) {
    ahoi::NavigationDomainPillView* const view = pill();
    return view && view->identity().domain == domain &&
           view->identity().security == security;
  }

  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
};

IN_PROC_BROWSER_TEST_F(AhoiNavigationDomainPillBrowserTest,
                       ShowsRegistrableDomainWithLockOrWarning) {
  if (!browser_view()->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi navigation surface";
  }
  ASSERT_TRUE(pill());
  // Where the notch was: seam and badge with their margin below (#108).
  EXPECT_EQ(ahoi::kDomainPillViewHeight, pill()->height());
  EXPECT_GE(pill()->width(), ahoi::visual_style::kNavigationRevealNotchWidth);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(),
      embedded_test_server()->GetURL("www.hafen.ahoi.de", "/title1.html")));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return ShowsIdentity(u"ahoi.de", Security::kWarning); }));
  EXPECT_TRUE(pill()->security_icon_for_testing()->GetVisible());
  // An http:// page reads "Nicht sicher" (user, 22 Nov).
  const std::u16string name = pill()->GetViewAccessibility().GetCachedName();
  EXPECT_TRUE(name.find(u"Nicht sicher") != std::u16string::npos ||
              name.find(u"Not secure") != std::u16string::npos)
      << name;
  EXPECT_EQ(name, pill()->GetRenderedTooltipText(gfx::Point()));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return ShowsIdentity(u"a.test", Security::kSecure); }));

  // A page without a host shows the bare pill.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return ShowsIdentity(u"", Security::kNone); }));
}

// #126: closing the last web tab leaves the empty window (sail scene), and
// its badge must not keep the closed page's domain. A new page shows its own
// domain again.
IN_PROC_BROWSER_TEST_F(AhoiNavigationDomainPillBrowserTest,
                       EmptyWindowShowsNoDomainOfAClosedPage) {
  if (!browser_view()->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi navigation surface";
  }
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("hafen.test", "/title1.html")));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return ShowsIdentity(u"hafen.test", Security::kWarning); }));

  TabStripModel* const tabs = browser()->tab_strip_model();
  ASSERT_EQ(1, tabs->count());
  tabs->DetachAndDeleteWebContentsAt(0);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return browser_view()
        ->multi_contents_view()
        ->IsAhoiEmptyStateVisibleForTesting();
  }));
  EXPECT_TRUE(ShowsIdentity(u"", Security::kNone));
  EXPECT_FALSE(pill()->security_icon_for_testing()->GetVisible());
  EXPECT_FALSE(pill()->domain_label_for_testing()->GetVisible());

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("bucht.test", "/title1.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return ShowsIdentity(u"bucht.test", Security::kWarning); }));
}

// Every step of the seam's morph into the row paints (#108, #124): the colour
// mix between seam and glass once wrapped a falling channel past 255 and
// crashed in SkColorSetARGB mid-animation.
IN_PROC_BROWSER_TEST_F(AhoiNavigationDomainPillBrowserTest,
                       PaintsEveryStepFromSeamToRow) {
  if (!browser_view()->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi navigation surface";
  }
  ahoi::NavigationDomainPillView* const view = pill();
  ASSERT_TRUE(view);
  ASSERT_FALSE(view->size().IsEmpty());
  for (const bool glass : {false, true}) {
    ahoi::appearance::SurfaceAppearance material;
    if (glass) {
      material.mode = ahoi::appearance::GlassMode::kGlass;
      material.background_color = ui::kColorSysSurface4;
      material.opacity = 0.78f;
    }
    view->SetMaterial(material);
    for (int step = 0; step <= 10; ++step) {
      view->SetMorphProgress(step / 10.0, /*reduced_motion=*/false,
                             /*revealing=*/step % 2 == 0);
      gfx::Canvas canvas(view->size(), 2.0f, /*is_opaque=*/false);
      view->OnPaintBackground(&canvas);
    }
  }
}

// On macOS a caption hit moves the window before Views sees the click. The
// handle and the card's first line must not count as caption, the frame beside
// the handle must.
IN_PROC_BROWSER_TEST_F(AhoiNavigationDomainPillBrowserTest,
                       HandleAndFirstPageLineAreNotWindowCaption) {
  if (!browser_view()->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi navigation surface";
  }
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("ahoi.de", "/title1.html")));
  ahoi::NavigationDomainPillView* const view = pill();
  ASSERT_TRUE(view);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return view->GetVisible() && view->GetCanProcessEventsWithinSubtree();
  }));
  const auto component = [&](gfx::Point point) {
    views::View::ConvertPointToTarget(browser_view(), browser_view()->parent(),
                                      &point);
    return browser_view()->NonClientHitTest(point);
  };
  const gfx::Rect card = browser_view()->contents_container()->bounds();
  ASSERT_GT(card.y(), 4);
  const int middle = view->bounds().CenterPoint().x();
  EXPECT_EQ(HTCLIENT, component({middle, card.y() - 4}));
  EXPECT_EQ(HTCLIENT, component({middle, card.y() + 1}));
  EXPECT_EQ(HTCLIENT, component({card.x() + 40, card.y() + 1}));
  EXPECT_EQ(HTNOWHERE, component({view->bounds().right() + 40, card.y() - 4}));
}

// The address-field focus goes through the macOS shortcut path.
#if BUILDFLAG(IS_MAC)
IN_PROC_BROWSER_TEST_F(AhoiNavigationDomainPillBrowserTest,
                       ClickFocusesTheAddressField) {
  if (!browser_view()->IsAhoiBrowserSurface()) {
    GTEST_SKIP() << "no Ahoi navigation surface";
  }
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("ahoi.de", "/title1.html")));
  ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));
  ahoi::NavigationDomainPillView* const view = pill();
  ASSERT_TRUE(view);

  views::test::ButtonTestApi(view).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON));
  LocationBarView* const location_bar = browser_view()->GetLocationBarView();
  ASSERT_TRUE(location_bar);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    views::View* const focused =
        browser_view()->GetFocusManager()->GetFocusedView();
    return focused && location_bar->Contains(focused);
  }));
}
#endif  // BUILDFLAG(IS_MAC)
