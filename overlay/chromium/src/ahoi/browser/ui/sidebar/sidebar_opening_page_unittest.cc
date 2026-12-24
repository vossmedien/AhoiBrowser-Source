// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_opening_page.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/navigation_simulator.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image_unittest_util.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

using Result = tab_tree::TabTreeStore::Result;

class SidebarOpeningPageTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    store_ = std::make_unique<tab_tree::TabTreeStore>();
    ASSERT_TRUE(store_->Initialize(dir_.GetPath().AppendASCII("tree")));
    const base::Time now = base::Time::Now();
    const tab_tree::Workspace workspace{
        .id = base::Uuid::GenerateRandomV4(),
        .name = u"Test",
        .sort_key = "a",
        .created_at = now,
        .modified_at = now};
    ASSERT_EQ(Result::kOk, store_->CreateWorkspace(workspace));
    page_ = {.id = base::Uuid::GenerateRandomV4(),
             .workspace_id = workspace.id,
             .type = tab_tree::TreeNodeType::kSavedPage,
             .title = u"Known title",
             .url = GURL("https://known.example/page"),
             .sort_key = "a",
             .created_at = now,
             .modified_at = now};
    ASSERT_EQ(Result::kOk, store_->CreateNode(page_));
    favicons_[page_.url] =
        ui::ImageModel::FromImage(gfx::test::CreateImage(16, SK_ColorRED));
    ON_CALL(tab_, GetContents()).WillByDefault(testing::Return(web_contents()));
  }
  void TearDown() override {
    store_.reset();
    ChromeRenderViewHostTestHarness::TearDown();
  }

  std::unique_ptr<content::NavigationSimulator> StartOpening(const GURL& url) {
    auto navigation =
        content::NavigationSimulator::CreateBrowserInitiated(url,
                                                             web_contents());
    navigation->SetKeepLoading(true);
    navigation->Start();
    return navigation;
  }
  OpenTabLook Look() {
    return GetOpenTabLook(&tab_, store_.get(), page_.id, favicons_);
  }

  base::ScopedTempDir dir_;
  std::unique_ptr<tab_tree::TabTreeStore> store_;
  tab_tree::TreeNode page_;
  std::map<GURL, ui::ImageModel> favicons_;
  tabs::MockTabInterface tab_;
};

TEST_F(SidebarOpeningPageTest, KeepsTheKnownLookUntilThePageHasItsOwn) {
  auto navigation = StartOpening(page_.url);
  EXPECT_EQ(u"Known title", Look().title);
  EXPECT_EQ(favicons_[page_.url], Look().favicon);

  // Committed, but the document has not named itself yet.
  navigation->Commit();
  EXPECT_EQ(u"Known title", Look().title);

  web_contents()->UpdateTitleForEntry(
      web_contents()->GetController().GetLastCommittedEntry(), u"Live title");
  EXPECT_TRUE(Look().title.empty());
  EXPECT_EQ(favicons_[page_.url], Look().favicon);
}

TEST_F(SidebarOpeningPageTest, APageWithoutTitleShowsItsAddressOnceLoaded) {
  auto navigation = StartOpening(page_.url);
  navigation->Commit();
  navigation->StopLoading();
  EXPECT_TRUE(Look().title.empty());
}

TEST_F(SidebarOpeningPageTest, AnotherAddressDoesNotBorrowTheKnownLook) {
  auto navigation = StartOpening(GURL("https://other.example/"));
  EXPECT_TRUE(Look().title.empty());
  EXPECT_TRUE(Look().favicon.IsEmpty());
}

TEST_F(SidebarOpeningPageTest, TheHostIsNoKnownTitle) {
  ASSERT_EQ(Result::kOk,
            store_->RenameNode(page_.id, u"known.example", base::Time::Now()));
  auto navigation = StartOpening(page_.url);
  EXPECT_TRUE(Look().title.empty());
}

}  // namespace
}  // namespace ahoi::sidebar
