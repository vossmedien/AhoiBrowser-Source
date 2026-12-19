// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_workspace_dots_view.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/visual_style.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/bind.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/paint_info.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

SidebarWorkspaceDotItem Dot(const base::Uuid& id,
                            std::u16string name,
                            bool active = false) {
  return SidebarWorkspaceDotItem{
      .workspace_id = id, .name = std::move(name), .active = active};
}

ui::KeyEvent Key(ui::KeyboardCode code) {
  return ui::KeyEvent(ui::EventType::kKeyPressed, code, ui::EF_NONE);
}

class SidebarWorkspaceDotsViewTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    widget_->SetBounds(gfx::Rect(0, 0, 220, 80));
    dots_ = widget_->SetContentsView(
        std::make_unique<SidebarWorkspaceDotsView>(
            base::BindLambdaForTesting([this] { return items_; }),
            base::BindLambdaForTesting([this](const base::Uuid& workspace_id) {
              activated_.push_back(workspace_id);
            })));
    widget_->Show();
  }

  void TearDown() override {
    dots_ = nullptr;
    widget_.reset();
    views::ViewsTestBase::TearDown();
  }

  // Publishing the projection and refreshing mirrors the host's refresh path.
  void Publish(std::vector<SidebarWorkspaceDotItem> items) {
    items_ = std::move(items);
    dots_->Refresh();
  }

  std::vector<SidebarWorkspaceDotItem> items_;
  std::vector<base::Uuid> activated_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<SidebarWorkspaceDotsView> dots_ = nullptr;
};

TEST_F(SidebarWorkspaceDotsViewTest, HiddenUntilASecondWorkspaceExists) {
  EXPECT_FALSE(dots_->GetVisible());
  const base::Uuid only = base::Uuid::GenerateRandomV4();
  Publish({Dot(only, u"Arbeit", /*active=*/true)});
  EXPECT_EQ(1u, dots_->dot_count());
  // One Workspace is already named by the selector above.
  EXPECT_FALSE(dots_->GetVisible());

  const base::Uuid second = base::Uuid::GenerateRandomV4();
  Publish({Dot(only, u"Arbeit", /*active=*/true), Dot(second, u"Privat")});
  EXPECT_TRUE(dots_->GetVisible());
  EXPECT_EQ(2u, dots_->dot_count());
}

TEST_F(SidebarWorkspaceDotsViewTest, DotsKeepSidebarOrderAndPublishActiveState) {
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  const base::Uuid third = base::Uuid::GenerateRandomV4();
  Publish({Dot(first, u"Arbeit"), Dot(second, u"Privat", /*active=*/true),
           Dot(third, u"Recherche")});

  ASSERT_EQ(3u, dots_->dot_count());
  EXPECT_EQ(3u, dots_->children().size());

  ui::AXNodeData strip;
  dots_->GetViewAccessibility().GetAccessibleNodeData(&strip);
  EXPECT_EQ(ax::mojom::Role::kToolbar, strip.role);
  EXPECT_EQ(u"Workspaces",
            strip.GetString16Attribute(ax::mojom::StringAttribute::kName));

  views::Button* const active = dots_->dot_at_for_testing(1);
  ASSERT_TRUE(active);
  // Hover names the Workspace; AX names and positions it.
  EXPECT_EQ(u"Privat", active->GetTooltipText());
  ui::AXNodeData active_ax;
  active->GetViewAccessibility().GetAccessibleNodeData(&active_ax);
  EXPECT_EQ(ax::mojom::Role::kButton, active_ax.role);
  EXPECT_EQ(u"Workspace Privat",
            active_ax.GetString16Attribute(ax::mojom::StringAttribute::kName));
  EXPECT_TRUE(active_ax.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));
  EXPECT_EQ(2, active_ax.GetIntAttribute(ax::mojom::IntAttribute::kPosInSet));
  EXPECT_EQ(3, active_ax.GetIntAttribute(ax::mojom::IntAttribute::kSetSize));

  views::Button* const inactive = dots_->dot_at_for_testing(0);
  ASSERT_TRUE(inactive);
  EXPECT_EQ(u"Arbeit", inactive->GetTooltipText());
  ui::AXNodeData inactive_ax;
  inactive->GetViewAccessibility().GetAccessibleNodeData(&inactive_ax);
  EXPECT_EQ(
      u"Workspace Arbeit",
      inactive_ax.GetString16Attribute(ax::mojom::StringAttribute::kName));
  EXPECT_FALSE(
      inactive_ax.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));
  EXPECT_EQ(dots_->selected_dot(), active);
}

TEST_F(SidebarWorkspaceDotsViewTest, ClickActivatesExactlyThatWorkspace) {
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  Publish({Dot(first, u"Arbeit", /*active=*/true), Dot(second, u"Privat")});

  views::Button* const target = dots_->dot_at_for_testing(1);
  ASSERT_TRUE(target);
  views::test::ButtonTestApi(target).NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed,
                                     gfx::Point(2, 2), gfx::Point(2, 2),
                                     ui::EventTimeForNow(), ui::EF_NONE,
                                     ui::EF_LEFT_MOUSE_BUTTON));
  // Activation is posted so the strip may rebuild itself under the click.
  EXPECT_TRUE(activated_.empty());
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1u, activated_.size());
  EXPECT_EQ(second, activated_.front());
}

TEST_F(SidebarWorkspaceDotsViewTest, ArrowsMoveSelectionAndEnterActivates) {
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  const base::Uuid third = base::Uuid::GenerateRandomV4();
  Publish({Dot(first, u"Arbeit", /*active=*/true), Dot(second, u"Privat"),
           Dot(third, u"Recherche")});

  views::Button* const first_dot = dots_->dot_at_for_testing(0);
  views::Button* const second_dot = dots_->dot_at_for_testing(1);
  views::Button* const third_dot = dots_->dot_at_for_testing(2);
  ASSERT_TRUE(first_dot && second_dot && third_dot);

  first_dot->RequestFocus();
  ASSERT_EQ(first_dot, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(first_dot->OnKeyPressed(Key(ui::VKEY_RIGHT)));
  EXPECT_EQ(second_dot, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(second_dot->OnKeyPressed(Key(ui::VKEY_RIGHT)));
  EXPECT_EQ(third_dot, widget_->GetFocusManager()->GetFocusedView());
  // Both ends wrap so a slider never dead-ends.
  EXPECT_TRUE(third_dot->OnKeyPressed(Key(ui::VKEY_RIGHT)));
  EXPECT_EQ(first_dot, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(first_dot->OnKeyPressed(Key(ui::VKEY_LEFT)));
  EXPECT_EQ(third_dot, widget_->GetFocusManager()->GetFocusedView());

  EXPECT_TRUE(third_dot->OnKeyPressed(Key(ui::VKEY_RETURN)));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1u, activated_.size());
  EXPECT_EQ(third, activated_.front());
}

TEST_F(SidebarWorkspaceDotsViewTest, RefreshKeepsFocusInsideTheStrip) {
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  Publish({Dot(first, u"Arbeit", /*active=*/true), Dot(second, u"Privat")});
  dots_->dot_at_for_testing(0)->RequestFocus();
  ASSERT_EQ(dots_->dot_at_for_testing(0),
            widget_->GetFocusManager()->GetFocusedView());

  // A Workspace switch rebuilds the strip; focus follows the active dot.
  Publish({Dot(first, u"Arbeit"), Dot(second, u"Privat", /*active=*/true)});
  EXPECT_EQ(dots_->selected_dot(), dots_->dot_at_for_testing(1));
  EXPECT_EQ(dots_->dot_at_for_testing(1),
            widget_->GetFocusManager()->GetFocusedView());

  // An unchanged projection never rebuilds, so focus and dots stay put.
  views::Button* const kept = dots_->dot_at_for_testing(1);
  dots_->Refresh();
  EXPECT_EQ(kept, dots_->dot_at_for_testing(1));
}

TEST_F(SidebarWorkspaceDotsViewTest, ManyWorkspacesStayCompactWithoutOverflow) {
  std::vector<SidebarWorkspaceDotItem> items;
  for (int index = 0; index < 30; ++index) {
    items.push_back(Dot(base::Uuid::GenerateRandomV4(),
                        u"Workspace " + base::NumberToString16(index),
                        /*active=*/index == 0));
  }
  Publish(std::move(items));

  ASSERT_EQ(30u, dots_->dot_count());
  // Slots shrink with the Workspace count instead of overflowing the sidebar.
  EXPECT_LE(dots_->GetPreferredSize().width(), 132);
  const int slot_width =
      dots_->dot_at_for_testing(0)->GetPreferredSize().width();
  EXPECT_GE(slot_width, 4);
  EXPECT_LE(slot_width, 18);
  EXPECT_EQ(slot_width * 30, dots_->GetPreferredSize().width());
}

TEST_F(SidebarWorkspaceDotsViewTest, HostLookupFindsTheStripForRefresh) {
  auto host = std::make_unique<views::View>();
  EXPECT_EQ(nullptr, SidebarWorkspaceDotsView::FromHost(*host));
  // The host refresh path must tolerate a host without a strip.
  SidebarWorkspaceDotsView::RefreshInHost(*host);

  auto* strip = host->AddChildView(std::make_unique<SidebarWorkspaceDotsView>(
      base::BindLambdaForTesting([this] { return items_; }),
      base::BindLambdaForTesting([](const base::Uuid&) {})));
  EXPECT_EQ(strip, SidebarWorkspaceDotsView::FromHost(*host));
  items_ = {Dot(base::Uuid::GenerateRandomV4(), u"Arbeit", /*active=*/true),
            Dot(base::Uuid::GenerateRandomV4(), u"Privat")};
  SidebarWorkspaceDotsView::RefreshInHost(*host);
  EXPECT_EQ(2u, strip->dot_count());
  EXPECT_TRUE(strip->GetVisible());
}

TEST_F(SidebarWorkspaceDotsViewTest, DotsPaintEachWorkspacesOwnAccentColor) {
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  Publish({SidebarWorkspaceDotItem{.workspace_id = first,
                                   .name = u"Voss",
                                   .active = true,
                                   .accent_argb =
                                       visual_style::kUserAccentViolet},
           SidebarWorkspaceDotItem{.workspace_id = second,
                                   .name = u"Kunden",
                                   .active = false,
                                   .accent_argb =
                                       visual_style::kUserAccentRed}});
  views::test::RunScheduledLayout(widget_.get());

  const auto paint_strip = [&]() {
    SkBitmap bitmap;
    dots_->Paint(views::PaintInfo::CreateRootPaintInfo(
        ui::CanvasPainter(&bitmap, dots_->size(), /*scale=*/1.0f,
                          SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
            .context(),
        dots_->size()));
    return bitmap;
  };

  views::Button* const active_dot = dots_->dot_at_for_testing(0);
  views::Button* const inactive_dot = dots_->dot_at_for_testing(1);
  ASSERT_TRUE(active_dot && inactive_dot);
  const SkBitmap strip_bmp = paint_strip();

  const gfx::Point active_center = active_dot->bounds().CenterPoint();
  const gfx::Point inactive_center = inactive_dot->bounds().CenterPoint();
  const SkColor active_color =
      strip_bmp.getColor(active_center.x(), active_center.y());
  const SkColor inactive_color =
      strip_bmp.getColor(inactive_center.x(), inactive_center.y());
  EXPECT_GT(SkColorGetA(active_color), 0u);
  EXPECT_GT(SkColorGetA(inactive_color), 0u);
  // Active violet pill differs clearly from inactive coral dot.
  EXPECT_NE(active_color, inactive_color);
  // Active dot renders as an elongated capsule (wider than tall) in 18dp slots.
  EXPECT_GT(SkColorGetA(strip_bmp.getColor(active_center.x() + 5,
                                           active_center.y())),
            0u);
  EXPECT_EQ(0u, SkColorGetA(strip_bmp.getColor(active_center.x(),
                                               active_center.y() + 5)));

  // Updating a Workspace's accent triggers a rebuild on Refresh().
  Publish({SidebarWorkspaceDotItem{.workspace_id = first,
                                   .name = u"Voss",
                                   .active = true,
                                   .accent_argb =
                                       visual_style::kUserAccentGreen},
           SidebarWorkspaceDotItem{.workspace_id = second,
                                   .name = u"Kunden",
                                   .active = false,
                                   .accent_argb =
                                       visual_style::kUserAccentRed}});
  views::test::RunScheduledLayout(widget_.get());
  const SkBitmap updated_bmp = paint_strip();
  const gfx::Point updated_center =
      dots_->dot_at_for_testing(0)->bounds().CenterPoint();
  const SkColor updated_color =
      updated_bmp.getColor(updated_center.x(), updated_center.y());
  EXPECT_NE(active_color, updated_color);
}

}  // namespace
}  // namespace ahoi::sidebar
