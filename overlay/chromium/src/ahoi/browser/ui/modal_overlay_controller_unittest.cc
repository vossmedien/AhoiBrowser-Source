// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/modal_overlay_controller.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/test/bind.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi {

namespace {

class ModalOverlayControllerTest : public views::ViewsTestBase {
 public:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    zero_duration_ = std::make_unique<gfx::ScopedAnimationDurationScaleMode>(
        gfx::ScopedAnimationDurationScaleMode::ZERO_DURATION);

    host_widget_ =
        CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    host_widget_->SetBounds(gfx::Rect(0, 0, 900, 600));
    auto host = std::make_unique<views::View>();
    window_host_ = host.get();
    center_anchor_ = host->AddChildView(std::make_unique<views::View>());
    center_anchor_->SetBoundsRect(gfx::Rect(240, 80, 660, 520));
    focus_view_ = host->AddChildView(std::make_unique<views::View>());
    focus_view_->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
    host_widget_->SetContentsView(std::move(host));
    host_widget_->Show();
    focus_view_->RequestFocus();

    controller_ =
        std::make_unique<ModalOverlayController>(window_host_, center_anchor_);

    auto panel_params = CreateParamsForTestWidget(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
    panel_params.parent = host_widget_->GetNativeView();
    panel_widget_ = CreateTestWidget(std::move(panel_params));
    panel_widget_->SetContentsView(std::make_unique<views::View>());
  }

  void TearDown() override {
    controller_.reset();
    panel_widget_.reset();
    host_widget_.reset();
    zero_duration_.reset();
    views::ViewsTestBase::TearDown();
  }

 protected:
  bool ShowPanel() {
    return controller_->ShowPanel(
        panel_widget_.get(),
        base::BindRepeating(&ModalOverlayControllerTest::ClosePanel,
                            base::Unretained(this)));
  }

  void ClosePanel() {
    ++close_count_;
    panel_widget_->Close();
  }

  std::unique_ptr<gfx::ScopedAnimationDurationScaleMode> zero_duration_;
  std::unique_ptr<views::Widget> host_widget_;
  std::unique_ptr<views::Widget> panel_widget_;
  raw_ptr<views::View> window_host_ = nullptr;
  raw_ptr<views::View> center_anchor_ = nullptr;
  raw_ptr<views::View> focus_view_ = nullptr;
  std::unique_ptr<ModalOverlayController> controller_;
  int close_count_ = 0;
};

TEST_F(ModalOverlayControllerTest,
       ScrimCoversWindowAndUsesContentsCenterAnchor) {
  EXPECT_FALSE(controller_->IsShowingAnyPanel());
  ASSERT_TRUE(ShowPanel());
  EXPECT_TRUE(controller_->IsShowingAnyPanel());
  views::View* const scrim = controller_->scrim_view_for_testing();
  ASSERT_TRUE(scrim);
  EXPECT_TRUE(scrim->GetVisible());
  EXPECT_EQ(window_host_->GetLocalBounds(), scrim->bounds());
  EXPECT_EQ(center_anchor_, controller_->center_anchor());
  EXPECT_TRUE(scrim->GetViewAccessibility().GetIsIgnored());

  window_host_->SetBoundsRect(gfx::Rect(0, 0, 1024, 720));
  EXPECT_EQ(window_host_->GetLocalBounds(), scrim->bounds());
}

TEST_F(ModalOverlayControllerTest,
       OutsidePressClosesExactlyOnceAndRestoresFocus) {
  ASSERT_TRUE(ShowPanel());
  views::View* const scrim = controller_->scrim_view_for_testing();
  ASSERT_TRUE(scrim);
  const ui::MouseEvent press(ui::EventType::kMousePressed, gfx::Point(),
                             gfx::Point(), ui::EventTimeForNow(),
                             ui::EF_LEFT_MOUSE_BUTTON,
                             ui::EF_LEFT_MOUSE_BUTTON);

  EXPECT_TRUE(scrim->OnMousePressed(press));
  EXPECT_TRUE(scrim->OnMousePressed(press));
  task_environment()->RunUntilIdle();

  EXPECT_EQ(1, close_count_);
  EXPECT_FALSE(controller_->IsShowingAnyPanel());
  EXPECT_FALSE(scrim->GetVisible());
  EXPECT_FALSE(controller_->IsShowingPanel(panel_widget_.get()));
  EXPECT_EQ(focus_view_, host_widget_->GetFocusManager()->GetFocusedView());
}

// The browser may move focus in its own window while a panel is open, for
// example to the pane of a newly activated split tab. Closing the panel must
// restore that view, not the one focused before the panel.
TEST_F(ModalOverlayControllerTest, RestoresFocusMovedWhileThePanelWasOpen) {
  views::View* const moved =
      window_host_->AddChildView(std::make_unique<views::View>());
  moved->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  ASSERT_TRUE(ShowPanel());
  moved->RequestFocus();
  host_widget_->GetFocusManager()->ClearFocus();

  controller_->NotifyPanelClosed(panel_widget_.get(), /*restore_focus=*/true);
  task_environment()->RunUntilIdle();

  EXPECT_FALSE(controller_->IsShowingAnyPanel());
  EXPECT_EQ(moved, host_widget_->GetFocusManager()->GetFocusedView());
}

// While the panel holds activation the browser may pick another focus target
// without moving focus, as BrowserView does for a split tab switch in an
// inactive window. Closing the panel must not refocus the old view.
TEST_F(ModalOverlayControllerTest, KeepsTheFocusTargetChosenWhileInactive) {
  views::View* const chosen =
      window_host_->AddChildView(std::make_unique<views::View>());
  chosen->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  ASSERT_TRUE(ShowPanel());
  views::FocusManager* const focus_manager = host_widget_->GetFocusManager();
  focus_manager->StoreFocusedView(/*clear_native_focus=*/false);
  focus_manager->SetStoredFocusView(chosen);

  controller_->NotifyPanelClosed(panel_widget_.get(), /*restore_focus=*/true);
  task_environment()->RunUntilIdle();

  // Host activation may restore the stored view meanwhile; whatever it does,
  // the old view is not refocused and the browser's choice stays the target.
  EXPECT_FALSE(controller_->IsShowingAnyPanel());
  EXPECT_NE(focus_view_, focus_manager->GetFocusedView());
  EXPECT_EQ(chosen, focus_manager->GetStoredFocusView());
}

TEST_F(ModalOverlayControllerTest, RejectsConcurrentPanel) {
  ASSERT_TRUE(ShowPanel());
  EXPECT_FALSE(
      controller_->ShowPanel(panel_widget_.get(), base::BindRepeating([] {})));
  EXPECT_EQ(0, close_count_);
}

TEST_F(ModalOverlayControllerTest, ImmediateDismissDoesNotInvokeClose) {
  ASSERT_TRUE(ShowPanel());
  controller_->DismissPanelImmediately(panel_widget_.get());
  task_environment()->RunUntilIdle();

  EXPECT_EQ(0, close_count_);
  EXPECT_FALSE(controller_->scrim_view_for_testing()->GetVisible());
  EXPECT_FALSE(controller_->IsShowingPanel(panel_widget_.get()));
}

// ADR 0012: the command bar's "Zusammenführen mit …" opens the merge dialog
// only after the command bar itself has closed.
TEST_F(ModalOverlayControllerTest, RunWhenIdleWaitsForTheActivePanel) {
  int runs = 0;
  controller_->RunWhenIdle(base::BindLambdaForTesting([&] { ++runs; }));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(1, runs);

  ASSERT_TRUE(ShowPanel());
  bool saw_idle_overlay = false;
  controller_->RunWhenIdle(base::BindLambdaForTesting([&] {
    ++runs;
    saw_idle_overlay = !controller_->IsShowingAnyPanel();
  }));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(1, runs);

  ASSERT_TRUE(controller_->RequestClose(panel_widget_.get()));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(2, runs);
  EXPECT_TRUE(saw_idle_overlay);
  EXPECT_EQ(1, close_count_);
}

TEST_F(ModalOverlayControllerTest, RunWhenIdleCallbackMayOpenTheNextPanel) {
  ASSERT_TRUE(ShowPanel());
  auto next_params = CreateParamsForTestWidget(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  next_params.parent = host_widget_->GetNativeView();
  std::unique_ptr<views::Widget> next_panel =
      CreateTestWidget(std::move(next_params));
  next_panel->SetContentsView(std::make_unique<views::View>());
  bool next_shown = false;
  int later_runs = 0;
  controller_->RunWhenIdle(base::BindLambdaForTesting([&] {
    next_shown =
        controller_->ShowPanel(next_panel.get(), base::BindRepeating([] {}));
  }));
  controller_->RunWhenIdle(base::BindLambdaForTesting([&] { ++later_runs; }));

  controller_->DismissPanelImmediately(panel_widget_.get());
  task_environment()->RunUntilIdle();
  EXPECT_TRUE(next_shown);
  EXPECT_TRUE(controller_->IsShowingPanel(next_panel.get()));
  // The second callback waits for the panel the first one opened.
  EXPECT_EQ(0, later_runs);

  controller_->DismissPanelImmediately(next_panel.get());
  task_environment()->RunUntilIdle();
  EXPECT_EQ(1, later_runs);
}

}  // namespace

}  // namespace ahoi
