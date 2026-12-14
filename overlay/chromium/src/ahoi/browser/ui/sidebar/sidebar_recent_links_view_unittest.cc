// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"

#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "components/vector_icons/vector_icons.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

views::Button* FindButton(views::View* view,
                          const std::u16string& name_prefix) {
  if (auto* button = views::AsViewClass<views::Button>(view)) {
    ui::AXNodeData data;
    button->GetViewAccessibility().GetAccessibleNodeData(&data);
    if (data.GetString16Attribute(ax::mojom::StringAttribute::kName)
            .starts_with(name_prefix)) {
      return button;
    }
  }
  for (views::View* child : view->children()) {
    if (auto* button = FindButton(child, name_prefix)) {
      return button;
    }
  }
  return nullptr;
}

std::vector<RecentGroupLink> UnvisitedPages(size_t count) {
  std::vector<RecentGroupLink> pages;
  for (size_t index = 0; index < count; ++index) {
    pages.push_back({.node_id = base::Uuid::GenerateRandomV4(),
                     .title = base::UTF8ToUTF16("Page " +
                                               std::to_string(index + 1)),
                     .url = GURL("https://example.test/same-url")});
  }
  return pages;
}

class SidebarRecentLinksViewTest : public views::ViewsTestBase {};

TEST_F(SidebarRecentLinksViewTest,
       UnvisitedDuplicateUrlsKeepIdentityAcrossPagesAndFaviconUpdates) {
  auto pages = UnvisitedPages(5);
  const base::Uuid fifth_id = pages.back().node_id;
  base::Uuid activated;
  size_t icon_requests = 0;
  auto view = CreateGroupRecentLinksView(
      std::move(pages),
      base::BindLambdaForTesting(
          [&](const base::Uuid& id) { activated = id; }),
      base::BindLambdaForTesting([](bool) {}),
      base::BindLambdaForTesting([&](const RecentGroupLink&) {
        ++icon_requests;
        return ui::ImageModel();
      }));
  EXPECT_EQ(4u, icon_requests);
  EXPECT_EQ(nullptr, FindButton(view.get(), u"Page 5,"));
  const gfx::Size first_page_size = view->GetPreferredSize({});
  auto* previous = FindButton(view.get(), u"Previous");
  if (!previous) {
    previous = FindButton(view.get(), u"Zurück");
  }
  ASSERT_NE(nullptr, previous);
  EXPECT_FALSE(previous->GetEnabled());
  auto* next = FindButton(view.get(), u"Next");
  if (!next) {
    next = FindButton(view.get(), u"Weiter");
  }
  ASSERT_NE(nullptr, next);
  ASSERT_TRUE(next->GetEnabled());
  views::test::ButtonTestApi(next).NotifyDefaultMouseClick();
  EXPECT_EQ(5u, icon_requests);
  EXPECT_TRUE(previous->GetEnabled());
  EXPECT_FALSE(next->GetEnabled());
  EXPECT_EQ(first_page_size, view->GetPreferredSize({}));
  views::test::ButtonTestApi(previous).NotifyDefaultMouseClick();
  EXPECT_EQ(9u, icon_requests);
  EXPECT_FALSE(previous->GetEnabled());
  EXPECT_TRUE(next->GetEnabled());
  EXPECT_EQ(first_page_size, view->GetPreferredSize({}));
  EXPECT_EQ(nullptr, FindButton(view.get(), u"Page 5,"));
  views::test::ButtonTestApi(next).NotifyDefaultMouseClick();
  auto* fifth = FindButton(view.get(), u"Page 5, example.test");
  ASSERT_NE(nullptr, fifth);
  UpdateGroupRecentLinkFavicon(
      view.get(), GURL("https://example.test/same-url"),
      ui::ImageModel::FromVectorIcon(vector_icons::kSearchIcon));
  EXPECT_EQ(fifth, FindButton(view.get(), u"Page 5, example.test"));
  EXPECT_EQ(10u, icon_requests);
  views::test::ButtonTestApi(fifth).NotifyDefaultMouseClick();
  EXPECT_EQ(fifth_id, activated);
}

TEST_F(SidebarRecentLinksViewTest, LargeFolderRequestsOnlyVisibleIcons) {
  size_t icon_requests = 0;
  auto view = CreateGroupRecentLinksView(
      UnvisitedPages(10000),
      base::BindLambdaForTesting([](const base::Uuid&) {}),
      base::BindLambdaForTesting([](bool) {}),
      base::BindLambdaForTesting([&](const RecentGroupLink&) {
        ++icon_requests;
        return ui::ImageModel();
      }));
  EXPECT_EQ(4u, icon_requests);
  EXPECT_NE(nullptr, FindButton(view.get(), u"Page 4,"));
  EXPECT_EQ(nullptr, FindButton(view.get(), u"Page 5,"));
}

TEST_F(SidebarRecentLinksViewTest, SearchReachesLastPageAndPreservesFocus) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* view = widget->SetContentsView(CreateGroupRecentLinksView(
      UnvisitedPages(5), base::BindLambdaForTesting([](const base::Uuid&) {}),
      base::BindLambdaForTesting([](bool) {})));
  widget->SetSize(gfx::Size(260, 280));
  widget->Show();
  auto* search = views::AsViewClass<views::Textfield>(
      view->children().front()->children().back());
  ASSERT_NE(nullptr, search);
  search->RequestFocus();
  ASSERT_TRUE(search->HasFocus());
  const gfx::Size first_page_size = view->GetPreferredSize({});
  EXPECT_EQ(260, first_page_size.width());
  EXPECT_LE(first_page_size.height(), 280);
  constexpr auto kAfter =
      ui::TextInputClient::InsertTextCursorBehavior::kMoveCursorAfterText;
  search->InsertText(u"page 5", kAfter);
  EXPECT_NE(nullptr, FindButton(view, u"Page 5,"));
  EXPECT_EQ(nullptr, FindButton(view, u"Page 1,"));
  EXPECT_FALSE(view->children().back()->GetVisible());
  EXPECT_TRUE(search->HasFocus());

  search->SelectAll(false);
  search->InsertText(u"absent", kAfter);
  EXPECT_EQ(nullptr, FindButton(view, u"Page 5,"));
  EXPECT_FALSE(view->children().back()->GetVisible());
  EXPECT_TRUE(search->HasFocus());

  search->SelectAll(false);
  search->InsertText(u"page", kAfter);
  EXPECT_NE(nullptr, FindButton(view, u"Page 1,"));
  EXPECT_EQ(nullptr, FindButton(view, u"Page 5,"));
  EXPECT_TRUE(view->children().back()->GetVisible());
  EXPECT_EQ(first_page_size, view->GetPreferredSize({}));
  EXPECT_TRUE(search->HasFocus());
}

TEST_F(SidebarRecentLinksViewTest, SmallViewportReducesMaterializedRows) {
  size_t icon_requests = 0;
  auto view = CreateGroupRecentLinksView(
      UnvisitedPages(5), base::BindLambdaForTesting([](const base::Uuid&) {}),
      base::BindLambdaForTesting([](bool) {}),
      base::BindLambdaForTesting([&](const RecentGroupLink&) {
        ++icon_requests;
        return ui::ImageModel();
      }),
      gfx::Size(260, 200));
  EXPECT_GT(icon_requests, 0u);
  EXPECT_LT(icon_requests, 4u);
  EXPECT_LE(view->GetPreferredSize({}).height(), 200);
}

// #135: folding the hovered folder open animates its row, re-synchronizes the
// tree and can narrow the viewport for a scrollbar. The history bubble must
// stay where it opened instead of chasing each intermediate row frame.
TEST_F(SidebarRecentLinksViewTest, BubbleStaysStillWhileAnchorRowMoves) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(100, 100, 300, 600));
  auto* contents = widget->SetContentsView(std::make_unique<views::View>());
  auto* row = contents->AddChildView(std::make_unique<views::View>());
  row->SetBoundsRect(gfx::Rect(8, 120, 268, 32));
  widget->Show();
  const gfx::Rect opened_row = row->GetAnchorBoundsInScreen();

  std::unique_ptr<views::BubbleDialogDelegate> delegate =
      CreateGroupRecentBubbleDelegate(*row,
                                      /*sidebar_on_trailing_edge=*/false);
  // The row stays the anchor for activation and focus traversal.
  EXPECT_EQ(row, delegate->GetAnchorView());
  auto bubble_contents = std::make_unique<views::View>();
  bubble_contents->SetPreferredSize(gfx::Size(220, 160));
  delegate->SetContentsView(std::move(bubble_contents));
  std::unique_ptr<views::Widget> bubble =
      views::BubbleDialogDelegate::CreateBubble(
          delegate.get(),
          base::DoNothingAs<void(views::Widget::ClosedReason)>());
  ASSERT_TRUE(bubble);
  bubble->ShowInactive();
  const gfx::Rect opened_bubble = bubble->GetWindowBoundsInScreen();

  // Fold frames: a scrollbar narrows the row, the content shifts it, and the
  // tree settles it again. Each would re-place a bubble with a live anchor.
  for (const gfx::Rect& frame :
       {gfx::Rect(8, 120, 253, 32), gfx::Rect(8, 96, 253, 32),
        gfx::Rect(8, 120, 268, 32)}) {
    row->SetBoundsRect(frame);
    delegate->OnAnchorBoundsChanged();
    EXPECT_EQ(opened_row, delegate->GetAnchorRect());
    EXPECT_EQ(opened_bubble, bubble->GetWindowBoundsInScreen());
  }

  bubble->CloseNow();
  bubble.reset();
  delegate.reset();
}

}  // namespace
}  // namespace ahoi::sidebar
