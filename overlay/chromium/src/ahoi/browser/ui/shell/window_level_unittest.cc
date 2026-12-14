// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_level.h"

#include <memory>
#include <vector>

#include "ahoi/browser/ui/shell/window_level_badge.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/ui_base_types.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::window_level {
namespace {

class WindowLevelTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    widget_->SetContentsView(std::make_unique<views::View>());
    widget_->Show();
  }

  void TearDown() override {
    widget_.reset();
    views::ViewsTestBase::TearDown();
  }

  std::unique_ptr<views::Widget> widget_;
};

// Issue #81 criterion 1: the window floats and the change is announced.
TEST_F(WindowLevelTest, ToggleFloatsTheWindowAndNotifies) {
  std::vector<views::Widget*> changed;
  auto subscription = AddObserver(base::BindRepeating(
      [](std::vector<views::Widget*>* changed, views::Widget* widget) {
        changed->push_back(widget);
      },
      &changed));
  EXPECT_FALSE(IsAlwaysOnTop(widget_.get()));

  EXPECT_TRUE(ToggleAlwaysOnTop(widget_->GetNativeWindow()));
  EXPECT_TRUE(IsAlwaysOnTop(widget_.get()));
  EXPECT_TRUE(IsAlwaysOnTop(widget_->GetNativeWindow()));
  EXPECT_EQ(ui::ZOrderLevel::kFloatingWindow, widget_->GetZOrderLevel());

  // Setting the same state again announces nothing.
  SetAlwaysOnTop(widget_.get(), true);
  EXPECT_EQ(1u, changed.size());

  EXPECT_FALSE(ToggleAlwaysOnTop(widget_->GetNativeWindow()));
  EXPECT_EQ(ui::ZOrderLevel::kNormal, widget_->GetZOrderLevel());
  EXPECT_EQ((std::vector<views::Widget*>{widget_.get(), widget_.get()}),
            changed);
}

TEST_F(WindowLevelTest, NullWindowIsNeverOnTop) {
  EXPECT_FALSE(IsAlwaysOnTop(static_cast<const views::Widget*>(nullptr)));
  SetAlwaysOnTop(nullptr, true);
  EXPECT_FALSE(ToggleAlwaysOnTop(gfx::NativeWindow()));
}

// The state is visible at the window: the badge follows its own widget only.
TEST_F(WindowLevelTest, BadgeShowsOnlyWhileItsWindowFloats) {
  views::View* badge =
      widget_->GetContentsView()->AddChildView(CreateWindowLevelBadge());
  EXPECT_FALSE(badge->GetVisible());
  // It lies over the page and never takes the page's clicks.
  EXPECT_FALSE(badge->GetCanProcessEventsWithinSubtree());

  std::unique_ptr<views::Widget> other =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  SetAlwaysOnTop(other.get(), true);
  EXPECT_FALSE(badge->GetVisible());

  SetAlwaysOnTop(widget_.get(), true);
  EXPECT_TRUE(badge->GetVisible());
  SetAlwaysOnTop(widget_.get(), false);
  EXPECT_FALSE(badge->GetVisible());
}

TEST_F(WindowLevelTest, BadgeSitsAtTheTopRightOfTheContentCard) {
  std::unique_ptr<views::View> badge = CreateWindowLevelBadge();
  const gfx::Rect card(100, 40, 600, 400);
  const gfx::Rect bounds = WindowLevelBadgeBounds(card, *badge);
  EXPECT_FALSE(bounds.IsEmpty());
  EXPECT_EQ(card.right() - 8, bounds.right());
  EXPECT_EQ(card.y() + 8, bounds.y());
  EXPECT_TRUE(card.Contains(bounds));
}

TEST(WindowLevelBadgeTextTest, GermanAndEnglish) {
  EXPECT_EQ(u"Im Vordergrund", WindowLevelBadgeLabel(/*german=*/true));
  EXPECT_EQ(u"On top", WindowLevelBadgeLabel(/*german=*/false));
  EXPECT_NE(WindowLevelBadgeTooltip(true), WindowLevelBadgeTooltip(false));
}

}  // namespace
}  // namespace ahoi::window_level
