// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_site_groups.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_site_group_views.h"
#include "ahoi/browser/ui/site_groups/site_group_prefs.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

class SidebarSiteGroupsTest : public test_support::SessionBridgeTest {
 public:
  void SetUp() override {
    SessionBridgeTest::SetUp();
    SidebarSiteGroups::Host host;
    host.workspace = base::BindRepeating(
        [](const base::Uuid& id) { return std::optional<base::Uuid>(id); },
        space_);
    host.refresh = base::BindRepeating([](int* count) { ++*count; },
                                       base::Unretained(&refreshes_));
    host.open_settings = base::DoNothing();
    host.close = base::DoNothing();
    host.show_dialog = base::DoNothing();
    // The menus take their colors from the window.
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
    params.context = GetContext();
    params.bounds = gfx::Rect(260, 400);
    widget_->Init(std::move(params));
    rows_ = widget_->SetContentsView(std::make_unique<views::View>());
    groups_ =
        std::make_unique<SidebarSiteGroups>(rows_, profile(), std::move(host));
  }

  void TearDown() override {
    groups_.reset();
    rows_ = nullptr;
    widget_.reset();
    SessionBridgeTest::TearDown();
  }

 protected:
  void TurnOn() {
    profile()->GetPrefs()->SetBoolean(site_groups::kSiteGroupsEnabledPref,
                                      true);
  }

  tabs::TabInterface* AddPage(const char* url) {
    AddTab(browser(), GURL(url));
    return browser()->GetTabStripModel()->GetActiveTab();
  }

  // Presents the tab strip the way the sidebar does.
  void Present(const tabs::TabInterface* active) {
    groups_->Clear();
    rows_->RemoveAllChildViews();
    TabStripModel* const model = browser()->GetTabStripModel();
    for (int index = 0; index < model->count(); ++index) {
      tabs::TabInterface* const tab = model->GetTabAtIndex(index);
      rows_->AddChildView(CreateOpenTabRowView(
          tab, std::nullopt, ui::ImageModel(), std::nullopt, std::u16string(),
          tab == active, false, false, base::DoNothing(), base::DoNothing(), {},
          base::DoNothing(), base::DoNothing(), base::DoNothing(),
          base::DoNothing(), {}, {}, nullptr));
    }
    groups_->Arrange(false, active);
  }

  // The rows from top to bottom: "[key]" for a header, "-" for the end of the
  // groups, else the host of the tab, in parentheses while it is hidden.
  std::vector<std::string> Shown() const {
    std::vector<std::string> shown;
    for (views::View* const child : rows_->children()) {
      if (const auto* header =
              views::AsViewClass<SidebarSiteGroupHeader>(child)) {
        shown.push_back("[" + header->key() + "]");
      } else if (views::IsViewClass<SidebarSiteGroupEnd>(child)) {
        shown.push_back("-");
      } else {
        const std::string host(GetOpenTabForView(child)
                                   ->GetContents()
                                   ->GetLastCommittedURL()
                                   .host());
        shown.push_back(child->GetVisible() ? host : "(" + host + ")");
      }
    }
    return shown;
  }

  const base::Uuid space_ = base::Uuid::GenerateRandomV4();
  int refreshes_ = 0;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> rows_ = nullptr;
  std::unique_ptr<SidebarSiteGroups> groups_;
};

using Rows = std::vector<std::string>;

TEST_F(SidebarSiteGroupsTest, CollectsByWebsiteWithoutMovingTabs) {
  tabs::TabInterface* const first = AddPage("https://x.com/a");
  AddPage("https://news.example/");
  AddPage("https://twitter.com/b");
  const Rows plain{"twitter.com", "news.example", "x.com"};

  Present(first);
  EXPECT_EQ(plain, Shown());
  EXPECT_TRUE(groups_->ShownTabs().empty());

  TurnOn();
  EXPECT_EQ(1, refreshes_);
  Present(first);
  EXPECT_EQ((Rows{"[base-x]", "twitter.com", "x.com", "-", "news.example"}),
            Shown());
  EXPECT_EQ(3u, groups_->ShownTabs().size());
  // The tab strip keeps its order, so the synced order does too.
  EXPECT_EQ(2, browser()->GetTabStripModel()->GetIndexOfTab(first));

  // Taking the headers out leaves only the host's own rows.
  groups_->Clear();
  EXPECT_EQ(3u, rows_->children().size());

  // A search shows the plain list.
  rows_->RemoveAllChildViews();
  profile()->GetPrefs()->SetBoolean(site_groups::kSiteGroupsEnabledPref, false);
  Present(first);
  EXPECT_EQ(plain, Shown());
}

TEST_F(SidebarSiteGroupsTest, ClosedGroupKeepsTheActiveTabVisible) {
  tabs::TabInterface* const first = AddPage("https://x.com/a");
  tabs::TabInterface* const other = AddPage("https://news.example/");
  tabs::TabInterface* const second = AddPage("https://twitter.com/b");
  TurnOn();
  site_groups::SetSiteGroupCollapsed(
      *profile()->GetPrefs(), space_.AsLowercaseString(), "base-x", true);
  Present(first);
  EXPECT_EQ((Rows{"[base-x]", "(twitter.com)", "x.com", "-", "news.example"}),
            Shown());
  groups_->OnActiveTabChanged(second);
  EXPECT_EQ((Rows{"[base-x]", "twitter.com", "(x.com)", "-", "news.example"}),
            Shown());
  groups_->OnActiveTabChanged(other);
  EXPECT_EQ((Rows{"[base-x]", "(twitter.com)", "(x.com)", "-", "news.example"}),
            Shown());
}

TEST_F(SidebarSiteGroupsTest, DraggedOutTabStaysOutUntilDraggedBack) {
  tabs::TabInterface* const first = AddPage("https://x.com/a");
  tabs::TabInterface* const other = AddPage("https://news.example/");
  tabs::TabInterface* const second = AddPage("https://twitter.com/b");
  TurnOn();
  Present(first);
  groups_->OnTabDropped(first->GetHandle().raw_value(), other);
  Present(first);
  EXPECT_EQ((Rows{"[base-x]", "twitter.com", "-", "news.example", "x.com"}),
            Shown());
  groups_->OnTabDropped(first->GetHandle().raw_value(), second);
  Present(first);
  EXPECT_EQ((Rows{"[base-x]", "twitter.com", "x.com", "-", "news.example"}),
            Shown());
}

TEST_F(SidebarSiteGroupsTest, TabMenuNeedsTheFeature) {
  tabs::TabInterface* const page = AddPage("https://news.example/");
  EXPECT_FALSE(groups_->CreateTabMenu(page));
  TurnOn();
  Present(page);
  const auto menu = groups_->CreateTabMenu(page);
  ASSERT_TRUE(menu);
  EXPECT_GT(menu->GetItemCount(), 0u);
}

}  // namespace
}  // namespace ahoi::sidebar
