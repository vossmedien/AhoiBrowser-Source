// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

class FloatingBrowserViewEmptyWindowBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {};

IN_PROC_BROWSER_TEST_F(FloatingBrowserViewEmptyWindowBrowserTest,
                       AhoiImportCommandFromEmptyWindowOpensSettings) {
  TabStripModel* const model = browser()->GetTabStripModel();
  ASSERT_EQ(1, model->count());
  model->DetachAndDeleteWebContentsAt(0);
  ASSERT_EQ(0, model->count());
  ASSERT_EQ(TabStripModel::kNoTab, model->active_index());

  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_IMPORT_SETTINGS));
  ASSERT_EQ(1, model->count());
  content::WebContents* const contents = model->GetActiveWebContents();
  ASSERT_TRUE(contents);
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_EQ(GURL("chrome://settings/importData"), contents->GetLastCommittedURL());
  EXPECT_EQ(1, model->count());
}

}  // namespace
