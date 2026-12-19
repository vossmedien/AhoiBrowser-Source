// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// An empty workspace keeps another workspace's tab active in the shared tab
// model. The translate button must not act on that hidden tab. Only presses
// that have to be refused are made here: nothing is translated.

#include "ahoi/browser/ui/translate/translate_toolbar_button.h"

#include <memory>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/translate/page_translation_tab_helper.h"
#include "ahoi/browser/translate/page_translator.h"
#include "ahoi/browser/ui/translate/translate_strings.h"
#include "base/callback_list.h"
#include "base/test/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

using translate::PageTranslationTabHelper;
using translate::PageTranslator;

class TranslateToolbarButtonTest : public test_support::AhoiBrowserWindowTest {
 public:
  void SetUp() override {
    AhoiBrowserWindowTest::SetUp();
    ASSERT_FALSE(HasFatalFailure());
    AddTab(browser(), GURL("https://example.com/"));
    button_ = CreateTranslateToolbarButtonForTesting(
        browser(), base::BindLambdaForTesting([this] { return empty_; }),
        empty_changed_);
  }

  void TearDown() override {
    button_.reset();
    AhoiBrowserWindowTest::TearDown();
  }

 protected:
  void ShowEmptyWorkspace(bool empty) {
    empty_ = empty;
    empty_changed_.Notify();
  }

  // Runs the pressed callback even when the button is disabled.
  void Press() {
    views::test::ButtonTestApi(views::AsViewClass<views::Button>(button_.get()))
        .NotifyClick(ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_SPACE,
                                  ui::EF_NONE));
  }

  PageTranslator::State ActiveTabState() {
    return PageTranslationTabHelper::FromWebContents(
               browser()->GetTabStripModel()->GetActiveWebContents())
        ->translator()
        .state();
  }

  bool empty_ = false;
  base::RepeatingClosureList empty_changed_;
  std::unique_ptr<views::View> button_;
};

TEST_F(TranslateToolbarButtonTest, EmptyWorkspaceDisablesAndReturnEnables) {
  EXPECT_TRUE(button_->GetVisible());
  EXPECT_TRUE(button_->GetEnabled());

  ShowEmptyWorkspace(true);
  EXPECT_TRUE(button_->GetVisible());
  EXPECT_FALSE(button_->GetEnabled());
  EXPECT_EQ(translate::ButtonLabel(PageTranslator::State::kIdle),
            button_->GetViewAccessibility().GetCachedName());

  ShowEmptyWorkspace(false);
  EXPECT_TRUE(button_->GetVisible());
  EXPECT_TRUE(button_->GetEnabled());
}

TEST_F(TranslateToolbarButtonTest, PressInEmptyWorkspaceLeavesHiddenTabAlone) {
  ShowEmptyWorkspace(true);
  Press();
  EXPECT_EQ(PageTranslator::State::kIdle, ActiveTabState());

  // Also when the surface changed and the button was not told yet.
  ShowEmptyWorkspace(false);
  empty_ = true;
  Press();
  EXPECT_EQ(PageTranslator::State::kIdle, ActiveTabState());
}

TEST_F(TranslateToolbarButtonTest, HiddenTabChangesKeepItDisabled) {
  ShowEmptyWorkspace(true);
  // The hidden tab loads another document.
  PageTranslationTabHelper::FromWebContents(
      browser()->GetTabStripModel()->GetActiveWebContents())
      ->translator()
      .Reset();
  EXPECT_FALSE(button_->GetEnabled());
}

// BrowserView drops the empty state for an inserted tab before this button
// hears of the tab, and does not announce it.
TEST_F(TranslateToolbarButtonTest, NewActiveTabEnables) {
  ShowEmptyWorkspace(true);
  ASSERT_FALSE(button_->GetEnabled());
  empty_ = false;
  AddTab(browser(), GURL("https://example.org/"));
  EXPECT_TRUE(button_->GetEnabled());
}

TEST_F(TranslateToolbarButtonTest, InsertedBackgroundTabRereadsTheEmptyState) {
  ShowEmptyWorkspace(true);
  ASSERT_FALSE(button_->GetEnabled());
  empty_ = false;
  NavigateParams params(browser(), GURL("https://example.org/"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewBackgroundTab;
  ::Navigate(&params);
  ASSERT_EQ(2, browser()->GetTabStripModel()->count());
  EXPECT_TRUE(button_->GetEnabled());
}

}  // namespace
}  // namespace ahoi
