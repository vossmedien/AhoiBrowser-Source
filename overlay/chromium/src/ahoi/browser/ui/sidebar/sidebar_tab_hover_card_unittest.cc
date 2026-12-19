// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_preview_controller.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tab_card_actions.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace ahoi::sidebar {

namespace {

constexpr int kTabHandle = 17;

gfx::ImageSkia MakeThumbnail() {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(320, 180);
  bitmap.eraseColor(SK_ColorRED);
  return gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
}

SidebarTabPreviewData CardData() {
  return SidebarTabPreviewData{
      .title = u"Hover",
      .thumbnails = {MakeThumbnail()},
      .actions = {SidebarTabCardButton{.action = SidebarTabCardAction::kSplit,
                                       .label = u"Open in split"}}};
}

views::ImageButton* FindActionButton(views::View* view) {
  if (auto* const button = views::AsViewClass<views::ImageButton>(view)) {
    return button;
  }
  for (views::View* const child : view->children()) {
    if (views::ImageButton* const button = FindActionButton(child)) {
      return button;
    }
  }
  return nullptr;
}

class SidebarTabHoverCardTest : public views::ViewsTestBase {
 public:
  SidebarTabHoverCardTest()
      : views::ViewsTestBase(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    views::ViewsTestBase::SetUp();
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    anchor_ = widget_->SetContentsView(std::make_unique<views::View>());
    widget_->SetSize(gfx::Size(320, 240));
    widget_->Show();
    controller_ = std::make_unique<SidebarTabPreviewController>(
        base::BindLambdaForTesting(
            [this](const SidebarTabPreviewTarget&) { return data_; }),
        base::BindLambdaForTesting(
            [this](const SidebarTabPreviewTarget& target,
                   const views::View* view) {
              return view == anchor_ && target.runtime_tab_handle == kTabHandle;
            }));
  }

  void TearDown() override {
    controller_.reset();
    anchor_ = nullptr;
    widget_.reset();
    views::ViewsTestBase::TearDown();
  }

  void AcceptActions() {
    controller_->SetActionCallback(base::BindLambdaForTesting(
        [this](const SidebarTabPreviewTarget& target,
               SidebarTabCardAction action) {
          ran_.emplace_back(target, action);
        }));
  }

  void HoverRow(bool hovered) {
    controller_->OnRuntimeTabHover(kTabHandle, anchor_, hovered);
  }

  void OpenCard() {
    HoverRow(true);
    task_environment()->FastForwardBy(base::Milliseconds(320));
  }

  void HoverCard(bool hovered) {
    views::View* const contents = card()->widget_delegate()->GetContentsView();
    const ui::MouseEvent event(hovered ? ui::EventType::kMouseEntered
                                       : ui::EventType::kMouseExited,
                               gfx::Point(), gfx::Point(),
                               base::TimeTicks::Now(), ui::EF_NONE,
                               ui::EF_NONE);
    if (hovered) {
      contents->OnMouseEntered(event);
    } else {
      contents->OnMouseExited(event);
    }
  }

  // The sidebar rebuilds its rows whenever a tab changes.
  void RemoveRow() {
    anchor_ = nullptr;
    widget_->SetContentsView(std::make_unique<views::View>());
  }

  views::Widget* card() {
    const auto owned =
        views::Widget::GetAllOwnedWidgets(widget_->GetNativeView());
    if (owned.empty()) {
      return nullptr;
    }
    return *owned.begin();
  }

  views::ImageButton* action_button() {
    views::Widget* const widget = card();
    return widget ? FindActionButton(
                        widget->widget_delegate()->GetContentsView())
                  : nullptr;
  }

  std::optional<SidebarTabPreviewData> data_ = CardData();
  std::vector<std::pair<SidebarTabPreviewTarget, SidebarTabCardAction>> ran_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> anchor_ = nullptr;
  std::unique_ptr<SidebarTabPreviewController> controller_;
};

TEST_F(SidebarTabHoverCardTest, APreviewWithoutActionsClosesWithItsRow) {
  AcceptActions();
  data_->actions.clear();
  OpenCard();
  ASSERT_TRUE(card());
  EXPECT_FALSE(action_button());

  HoverRow(false);
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ActionsNeedAHostThatRunsThem) {
  OpenCard();
  ASSERT_TRUE(card());
  EXPECT_FALSE(action_button());

  HoverRow(false);
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ACardWithActionsWaitsForThePointer) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());
  views::ImageButton* const button = action_button();
  ASSERT_TRUE(button);
  EXPECT_EQ(u"Open in split", button->GetViewAccessibility().GetCachedName());
  EXPECT_FALSE(card()->IsActive());

  HoverRow(false);
  task_environment()->FastForwardBy(visual_style::kRecentLinksHoverCloseDelay -
                                    base::Milliseconds(1));
  EXPECT_TRUE(card());
  task_environment()->FastForwardBy(base::Milliseconds(1));
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ReturningToTheRowKeepsTheCard) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());

  HoverRow(false);
  task_environment()->FastForwardBy(visual_style::kRecentLinksHoverCloseDelay /
                                    2);
  HoverRow(true);
  task_environment()->FastForwardBy(base::Milliseconds(320));
  EXPECT_TRUE(card());
}

TEST_F(SidebarTabHoverCardTest, ARemovedRowTakesItsCardAlong) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());

  RemoveRow();
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ACardUnderThePointerOutlivesItsRow) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());
  HoverRow(false);
  HoverCard(true);

  RemoveRow();
  controller_->Refresh();
  ASSERT_TRUE(card());
  views::ImageButton* const button = action_button();
  ASSERT_TRUE(button);
  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1u, ran_.size());
  EXPECT_EQ(SidebarTabPreviewTarget::RuntimeTab(kTabHandle), ran_[0].first);
}

TEST_F(SidebarTabHoverCardTest, ACardWithoutItsRowClosesWhenThePointerLeaves) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());
  HoverRow(false);
  HoverCard(true);
  RemoveRow();

  HoverCard(false);
  task_environment()->FastForwardBy(visual_style::kRecentLinksHoverCloseDelay);
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ACardWhoseTabIsGoneClosesWithItsRow) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(card());
  HoverRow(false);
  HoverCard(true);

  data_.reset();
  RemoveRow();
  controller_->Refresh();
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest, ChangedActionsRebuildTheCard) {
  AcceptActions();
  OpenCard();
  ASSERT_TRUE(action_button());

  data_->actions.clear();
  controller_->Refresh();
  ASSERT_TRUE(card());
  EXPECT_FALSE(action_button());
}

TEST_F(SidebarTabHoverCardTest, AnActionRunsForTheHoveredTabAndClosesTheCard) {
  AcceptActions();
  OpenCard();
  views::ImageButton* const button = action_button();
  ASSERT_TRUE(button);

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  // The action leaves the button's own event dispatch first.
  EXPECT_TRUE(ran_.empty());
  base::RunLoop().RunUntilIdle();

  ASSERT_EQ(1u, ran_.size());
  EXPECT_EQ(SidebarTabPreviewTarget::RuntimeTab(kTabHandle), ran_[0].first);
  EXPECT_EQ(SidebarTabCardAction::kSplit, ran_[0].second);
  EXPECT_FALSE(card());
}

TEST_F(SidebarTabHoverCardTest,
       InactiveCallbackFiresOnlyWhenPreviewOrCardFinishesClosing) {
  AcceptActions();
  int inactive_count = 0;
  controller_->SetInactiveCallback(
      base::BindLambdaForTesting([&] { ++inactive_count; }));

  EXPECT_FALSE(controller_->IsActive());
  OpenCard();
  EXPECT_TRUE(controller_->IsActive());
  EXPECT_EQ(0, inactive_count);

  // Moving from the row onto the card keeps the preview active.
  HoverRow(false);
  HoverCard(true);
  task_environment()->FastForwardBy(visual_style::kRecentLinksHoverCloseDelay);
  EXPECT_TRUE(controller_->IsActive());
  EXPECT_EQ(0, inactive_count);

  // Leaving the card closes it after the bridge delay and notifies once.
  HoverCard(false);
  task_environment()->FastForwardBy(visual_style::kRecentLinksHoverCloseDelay);
  EXPECT_FALSE(controller_->IsActive());
  EXPECT_EQ(1, inactive_count);

  // Redundant Hide() while already inactive does not re-fire.
  controller_->Hide();
  EXPECT_EQ(1, inactive_count);
}

}  // namespace

}  // namespace ahoi::sidebar
