// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

class CommandBarViewPointerTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    auto& bundle = ui::ResourceBundle::GetSharedInstance();
    for (int id : {IDS_AHOI_COMMAND_BAR_HINT_SELECT,
                   IDS_AHOI_COMMAND_BAR_HINT_OPEN,
                   IDS_AHOI_COMMAND_BAR_HINT_CLOSE,
                   IDS_AHOI_COMMAND_BAR_HINT_SITE_SEARCH}) {
      bundle.OverrideLocaleStringResource(id, u"hint");
    }
    view_ = CreateView();
  }

  void TearDown() override {
    view_.reset();
    views::ViewsTestBase::TearDown();
  }

  std::unique_ptr<CommandBarView> CreateView() {
    return std::make_unique<CommandBarView>(
        CommandBarDisposition::kCurrentTab, u"Search",
        base::BindRepeating([](std::u16string_view) {
          return std::vector<CommandBarSuggestion>{
              {.kind = CommandBarSuggestionKind::kLocalItem,
               .title = u"Project documentation",
               .subtitle = u"docs.test",
               .secondary_text = u"Gespeichert",
               .item = CommandItem{.type = CommandItemType::kSavedPage,
                                   .stable_id = "page-1",
                                   .url = GURL("https://docs.test/")},
               .destination_url = GURL("https://docs.test/")}};
        }),
        base::BindRepeating(&CommandBarViewPointerTest::Execute,
                            base::Unretained(this)),
        base::DoNothing(), base::DoNothing());
  }

  bool Execute(const CommandBarSuggestion&, std::u16string_view) {
    ++executions_;
    // Only the keyboard test keeps the view here; the others hand it to a
    // widget first.
    executed_override_ = view_ ? view_->accept_override() : std::nullopt;
    return true;
  }

  std::unique_ptr<CommandBarView> view_;
  int executions_ = 0;
  // The view's accept_override() while the execute callback ran.
  std::optional<CommandBarDisposition> executed_override_;
};

}  // namespace

TEST_F(CommandBarViewPointerTest, RowsReceiveThePointerOverTheirLabels) {
  std::unique_ptr<views::Widget> widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  CommandBarView* const view = widget->SetContentsView(std::move(view_));
  view->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  views::View* const row = view->row_for_testing(0);
  ASSERT_TRUE(row);
  row->SetBounds(0, 0, 580, 40);
  row->DeprecatedLayoutImmediately();
  // Hit testing stops at the row, so its OnMouseMoved sees every move and
  // not only the enter event.
  for (const gfx::Point point :
       {gfx::Point(20, 20), gfx::Point(120, 20), gfx::Point(560, 20)}) {
    EXPECT_EQ(row->GetEventHandlerForPoint(point), row) << point.ToString();
  }
}

TEST_F(CommandBarViewPointerTest, PointerMotionKeepsSelectedKeycapStable) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  auto* row = view_->row_for_testing(0);
  ASSERT_TRUE(row);
  views::View* keycap = row->children().back();
  ASSERT_TRUE(keycap->GetVisible());
  int changes = 0;
  auto subscription = keycap->AddVisibleChangedCallback(
      base::BindRepeating([](int* count) { ++*count; }, &changes));
  view_->HoverResultForTesting(0, gfx::Point(1, 1));
  view_->HoverResultForTesting(0, gfx::Point(60, 10));
  view_->HoverResultForTesting(0, gfx::Point(110, 10));
  EXPECT_EQ(0, changes);
  EXPECT_TRUE(keycap->GetVisible());
}

// Option+Return opens the accepted address as a split, Shift+Return as a
// preview; plain Return keeps the bar's own disposition.
TEST_F(CommandBarViewPointerTest, ReturnModifiersOverrideTheDisposition) {
  int expected_executions = 0;
  for (const auto& [flags, expected] :
       std::vector<std::pair<int, std::optional<CommandBarDisposition>>>{
           {ui::EF_NONE, std::nullopt},
           {ui::EF_ALT_DOWN, CommandBarDisposition::kSplit},
           {ui::EF_SHIFT_DOWN, CommandBarDisposition::kPeek}}) {
    view_ = CreateView();
    view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
    EXPECT_TRUE(view_->HandleKeyEventForTesting(
        ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, flags)));
    EXPECT_EQ(executions_, ++expected_executions);
    EXPECT_EQ(expected, executed_override_);
  }
}

TEST_F(CommandBarViewPointerTest, BubbleDrawsItsOwnShadowWithoutAnOutline) {
  views::BubbleDialogDelegate delegate(
      nullptr, views::BubbleBorder::FLOAT,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  ConfigureCommandBarBubble(delegate, visual_style::kCommandBarCornerRadius,
                            visual_style::kCommandBarShadowElevation);
  // Not DIALOG_SHADOW, which is NO_SHADOW on macOS and asks the window
  // server for a shadow with its dark rim.
  EXPECT_EQ(delegate.shadow_config().shadow_type,
            views::BubbleBorder::STANDARD_SHADOW);
  // An elevation suppresses BubbleBorder's stroke.
  EXPECT_EQ(delegate.shadow_config().elevation,
            visual_style::kCommandBarShadowElevation);
  EXPECT_EQ(delegate.GetCornerRadius(), visual_style::kCommandBarCornerRadius);
}

}  // namespace ahoi
