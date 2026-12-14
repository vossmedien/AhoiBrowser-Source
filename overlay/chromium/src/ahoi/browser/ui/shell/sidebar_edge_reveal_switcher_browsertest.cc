// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "content/public/browser/javascript_dialog_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"

namespace {

views::View* FindTabSwitcher(BrowserView* browser_view) {
  for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
           browser_view->GetWidget()->GetNativeView())) {
    views::WidgetDelegate* const delegate = widget->widget_delegate();
    if (delegate && browser_view->ahoi_modal_overlay_controller()->IsShowingPanel(
                        widget)) {
      return delegate->GetContentsView();
    }
  }
  return nullptr;
}

class AhoiSidebarEdgeRevealSwitcherBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {};

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealSwitcherBrowserTest,
                       SwitcherShrinksAfterConfirmedCloseAndKeepsCancelledTab) {
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  auto* const model = browser()->tab_strip_model();
  const auto left = model->GetTabAtIndex(0)->GetHandle();
  const auto right = model->GetTabAtIndex(1)->GetHandle();
  model->AddToNewSplit({0, 1},
                       split_tabs::SplitTabVisualData(
                           split_tabs::SplitTabLayout::kSideBySide),
                       split_tabs::SplitTabCreatedSource::kToolbarButton);
  ASSERT_TRUE(AddTabAtIndex(2, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  content::WebContents* const closing = model->GetWebContentsAt(2);
  const auto closing_tab = model->GetTabAtIndex(2)->GetHandle();
  ASSERT_TRUE(content::ExecJs(closing, R"(
    document.title = 'Close after confirmation';
    onbeforeunload = e => { e.preventDefault(); e.returnValue = ''; };
  )"));
  content::PrepContentsForBeforeUnloadTest(closing);
  model->ActivateTabAt(0);
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(ahoi::shortcuts::kTabSwitcher));
  auto* const panel = FindTabSwitcher(view);
  ASSERT_TRUE(panel);
  EXPECT_TRUE(panel->Contains(panel->GetFocusManager()->GetFocusedView()));
  ASSERT_TRUE(ui_test_utils::ShowAndFocusNativeWindow(
      panel->GetWidget()->GetNativeWindow()));
  const int original_height = panel->GetWidget()->GetWindowBoundsInScreen().height();
  ASSERT_TRUE(ui_test_utils::SendKeyPressToWindowSync(
      panel->GetWidget()->GetNativeWindow(), ui::VKEY_W, false, false, false,
      false));
  ui_test_utils::WaitForAppModalDialog();
  EXPECT_EQ(3, model->count());
  EXPECT_TRUE(closing_tab.Get());
  EXPECT_EQ(original_height, panel->GetWidget()->GetWindowBoundsInScreen().height());
  auto* const dialogs = closing->GetDelegate()->GetJavaScriptDialogManager(closing);
  ASSERT_TRUE(dialogs);
  ASSERT_TRUE(dialogs->HandleJavaScriptDialog(closing, /*accept=*/false, nullptr));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(3, model->count());
  EXPECT_TRUE(closing_tab.Get());
  EXPECT_EQ(original_height, panel->GetWidget()->GetWindowBoundsInScreen().height());

  ASSERT_TRUE(ui_test_utils::ShowAndFocusNativeWindow(
      panel->GetWidget()->GetNativeWindow()));
  ASSERT_TRUE(ui_test_utils::SendKeyPressToWindowSync(
      panel->GetWidget()->GetNativeWindow(), ui::VKEY_W, false, false, false,
      false));
  ui_test_utils::WaitForAppModalDialog();
  ASSERT_TRUE(dialogs->HandleJavaScriptDialog(closing, /*accept=*/true, nullptr));
  ASSERT_TRUE(base::test::RunUntil([&] { return model->count() == 2; }));
  EXPECT_FALSE(closing_tab.Get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return panel->GetWidget()->GetWindowBoundsInScreen().height() < original_height;
  }));
  EXPECT_EQ(left.Get(), model->GetTabAtIndex(0));
  EXPECT_EQ(right.Get(), model->GetTabAtIndex(1));
  EXPECT_EQ(left.Get()->GetSplit(), right.Get()->GetSplit());
  EXPECT_TRUE(view->ahoi_modal_overlay_controller()->IsShowingAnyPanel());
  model->RemoveSplit(left.Get()->GetSplit().value());
  right.Get()->Close();
  panel->GetWidget()->CloseNow();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(1, model->count());
  EXPECT_FALSE(view->ahoi_modal_overlay_controller()->IsShowingAnyPanel());
}

}  // namespace
