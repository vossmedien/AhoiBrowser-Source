// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_open_row_continuity.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/models/image_model.h"
#include "ui/display/screen.h"
#include "ui/display/test/test_screen.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

class FakeTab {
 public:
  FakeTab() {
    ON_CALL(tab_, GetWeakPtr()).WillByDefault([this] {
      return weak_factory_.GetWeakPtr();
    });
    ON_CALL(tab_, GetTitle())
        .WillByDefault(testing::Return(std::u16string(u"Seite")));
    ON_CALL(tab_, GetContents()).WillByDefault(testing::Return(nullptr));
  }
  tabs::TabInterface* get() { return &tab_; }

 private:
  tabs::MockTabInterface tab_;
  base::WeakPtrFactory<tabs::TabInterface> weak_factory_{&tab_};
};

class SidebarOpenRowContinuityTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    ViewsTestBase::SetUp();
    widget_ =
        CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    widget_->SetBounds(gfx::Rect(100, 100, 280, 300));
    rows_ = widget_->SetContentsView(CreateOpenTabsDropTargetView(
        CanDropOpenTabToTemporaryCallback(),
        DropOpenTabToTemporaryCallback()));
    Fill(/*active=*/0);
    widget_->Show();
    widget_->LayoutRootViewIfNecessary();
  }
  void TearDown() override {
    rows_ = nullptr;
    widget_.reset();
    ViewsTestBase::TearDown();
  }

  // Replaces every row the way the sidebar does.
  void Fill(size_t active) {
    rows_->RemoveAllChildViews();
    for (size_t index = 0; index < tabs_.size(); ++index) {
      rows_->AddChildView(CreateOpenTabRowView(
          tabs_[index].get(), std::nullopt, ui::ImageModel(), std::nullopt,
          std::u16string(), index == active, false, false, base::DoNothing(),
          base::DoNothing(), {}, base::DoNothing(), base::DoNothing(),
          base::DoNothing(), base::DoNothing(), {}, {}, nullptr));
    }
  }
  OpenTabRowView* Row(size_t index) {
    return views::AsViewClass<OpenTabRowView>(rows_->children()[index]);
  }

  gfx::AnimationTestApi::RenderModeResetter rich_ =
      gfx::AnimationTestApi::SetRichAnimationRenderMode(
          gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  std::array<FakeTab, 3> tabs_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> rows_ = nullptr;
  bool restoring_hover_ = false;
};

TEST_F(SidebarOpenRowContinuityTest, SelectionKeepsSlidingThroughARebuild) {
  SidebarSelectionSlide* const slide = OpenTabsSelectionSlide(rows_);
  ASSERT_TRUE(slide);
  UpdateOpenTabRowsActiveState(rows_, tabs_[1].get(),
                               /*reduced_motion=*/false);
  ASSERT_TRUE(slide->IsMovingTo(Row(1)));

  {
    SidebarOpenRowContinuity continuity(*rows_);
    Fill(/*active=*/1);
    EXPECT_FALSE(slide->IsMovingTo(Row(1)));
    continuity.Restore(restoring_hover_);
  }
  EXPECT_TRUE(slide->is_moving());
  EXPECT_TRUE(slide->IsMovingTo(Row(1)));

  // Somewhere else in the list there is nothing to slide to.
  {
    SidebarOpenRowContinuity continuity(*rows_);
    Fill(/*active=*/2);
    continuity.Restore(restoring_hover_);
  }
  EXPECT_FALSE(slide->is_moving());
}

TEST_F(SidebarOpenRowContinuityTest, RowUnderThePointerStaysHovered) {
  // A screen can only be registered while there is none.
  const base::ScopedClosureRunner restore_screen(base::BindOnce(
      [](display::Screen* native) { display::Screen::SetScreenInstance(native); },
      base::Unretained(display::Screen::SetScreenInstance(nullptr))));
  display::test::TestScreen screen(/*create_display=*/true,
                                   /*register_screen=*/true);
  screen.set_cursor_screen_point(
      Row(1)->GetBoundsInScreen().CenterPoint());
  {
    // The pointer has not entered a row yet: a rebuild does not invent it.
    SidebarOpenRowContinuity continuity(*rows_);
    Fill(/*active=*/0);
    continuity.Restore(restoring_hover_);
  }
  widget_->LayoutRootViewIfNecessary();
  EXPECT_FALSE(Row(1)->hovered());

  widget_->SynthesizeMouseMoveEvent();
  ASSERT_TRUE(Row(1)->hovered());
  {
    SidebarOpenRowContinuity continuity(*rows_);
    Fill(/*active=*/1);
    EXPECT_FALSE(Row(1)->hovered());
    continuity.Restore(restoring_hover_);
  }
  EXPECT_TRUE(Row(1)->hovered());
  EXPECT_FALSE(restoring_hover_);

  // The new row notices when the pointer leaves it.
  screen.set_cursor_screen_point(
      Row(2)->GetBoundsInScreen().CenterPoint());
  widget_->SynthesizeMouseMoveEvent();
  EXPECT_FALSE(Row(1)->hovered());
  EXPECT_TRUE(Row(2)->hovered());
}

}  // namespace
}  // namespace ahoi::sidebar
