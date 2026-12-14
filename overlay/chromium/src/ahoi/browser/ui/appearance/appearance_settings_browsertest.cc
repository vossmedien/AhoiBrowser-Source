// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <utility>

#include "ahoi/browser/session/command_service_factory.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "base/run_loop.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/glic/test_support/glic_test_environment.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/common/chrome_features.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "ui/views/view.h"

class AhoiAppearanceSettingsBrowserTest : public WebUIMochaBrowserTest {
 protected:
  AhoiAppearanceSettingsBrowserTest() {
    scoped_feature_list_.InitAndDisableFeature(
        features::kGlicDefaultTabContextSetting);
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }

 private:
  glic::GlicTestEnvironment glic_test_environment_{
      {.force_signin_and_glic_capability = false}};
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(AhoiAppearanceSettingsBrowserTest, AppearancePage) {
  RunTest("settings/appearance_page_test.js", "mocha.run()");
}

IN_PROC_BROWSER_TEST_F(AhoiAppearanceSettingsBrowserTest,
                       PrivateSidebarKeepsNativeTabsAndNormalPrefs) {
  Profile* const normal = browser()->GetProfile();
  PrefService* const prefs = normal->GetPrefs();
  const auto favorites =
      prefs->GetDict(ahoi::appearance::kSidebarFavoritesPref).Clone();
  const bool favorites_visible =
      prefs->GetBoolean(ahoi::appearance::kSidebarFavoritesVisiblePref);
  const bool bookmarks_visible =
      prefs->GetBoolean(ahoi::appearance::kSidebarBookmarkShelfVisiblePref);
  const int presentation =
      prefs->GetInteger(ahoi::sidebar::kSidebarPresentationModePref);

  BrowserWindowInterface* const private_browser = CreateIncognitoBrowser(normal);
  ASSERT_TRUE(private_browser->GetProfile()->IsOffTheRecord());
  auto* view = BrowserView::GetBrowserViewForBrowser(private_browser);
  auto* region = view->vertical_tab_strip_region_view_for_testing();
  ASSERT_TRUE(region);
  auto* host = region->ahoi_sidebar_tree_view();
  auto* container = ahoi::sidebar::GetPrivateBrowserSidebarTabContainer(host);
  ASSERT_TRUE(container);
  auto* native_strip = region->GetTabStripView();
  ASSERT_TRUE(native_strip);
  EXPECT_EQ(container, native_strip->parent());
  auto* controller = region->GetTabStripCollectionController();
  EXPECT_FALSE(
      ahoi::SessionBridgeFactory::GetForProfile(private_browser->GetProfile()));
  EXPECT_FALSE(
      ahoi::WorkspaceServiceFactory::GetForProfile(private_browser->GetProfile()));
  EXPECT_FALSE(
      ahoi::CommandServiceFactory::GetForProfile(private_browser->GetProfile()));

  chrome::NewTab(private_browser, NewTabTypes::kNewTabCommand);
  EXPECT_EQ(native_strip, region->GetTabStripView());
  EXPECT_EQ(controller, region->GetTabStripCollectionController());
  EXPECT_EQ(private_browser->GetProfile(),
            private_browser->GetTabStripModel()
                ->GetActiveWebContents()
                ->GetBrowserContext());

  EXPECT_TRUE(ahoi::sidebar::ToggleBrowserSidebarFloating(host));
  EXPECT_TRUE(ahoi::sidebar::ToggleBrowserSidebarVisibility(host));
  EXPECT_TRUE(ahoi::sidebar::RestoreBrowserSidebar(host));
  EXPECT_EQ(presentation,
            prefs->GetInteger(ahoi::sidebar::kSidebarPresentationModePref));
  EXPECT_EQ(favorites, prefs->GetDict(ahoi::appearance::kSidebarFavoritesPref));
  EXPECT_EQ(favorites_visible,
            prefs->GetBoolean(ahoi::appearance::kSidebarFavoritesVisiblePref));
  EXPECT_EQ(
      bookmarks_visible,
      prefs->GetBoolean(ahoi::appearance::kSidebarBookmarkShelfVisiblePref));

  // Host replacement and native Reset both rely on region-owned Clear. The
  // private frame must return the same native View before either teardown.
  auto previous = view->SetAhoiSidebarTreeView(nullptr);
  ASSERT_TRUE(previous);
  EXPECT_TRUE(container->children().empty());
  EXPECT_EQ(region, native_strip->parent());
  EXPECT_EQ(controller, region->GetTabStripCollectionController());
  view->SetAhoiSidebarTreeView(std::move(previous));
  EXPECT_EQ(container, native_strip->parent());
  EXPECT_EQ(native_strip, region->GetTabStripView());
  region->ResetTabStrip();
  EXPECT_TRUE(container->children().empty());
  EXPECT_FALSE(region->GetTabStripView());
  region->InitializeTabStrip();
  ASSERT_TRUE(region->GetTabStripView());
  EXPECT_EQ(container, region->GetTabStripView()->parent());
  base::RunLoop().RunUntilIdle();
  CloseBrowserSynchronously(private_browser);
}
