// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/progress_bar.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

class SidebarTabDensityTest : public views::ViewsTestBase {};

TEST_F(SidebarTabDensityTest, LoadingRingTracksIconAndStopsWithThePage) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* row = widget->SetContentsView(std::make_unique<views::View>());
  row->SetBounds(0, 0, 260, 42);
  auto* ring = row->AddChildView(CreateSidebarTabLoadingBar());
  widget->Show();
  EXPECT_FALSE(ring->GetVisible());
  EXPECT_FALSE(ring->GetCanProcessEventsWithinSubtree());

  const bool reduced = gfx::Animation::PrefersReducedMotion();
  gfx::Animation::SetPrefersReducedMotionForTesting(false);
  const gfx::Rect icon(12, 13, 16, 16);
  UpdateSidebarTabLoadingBar(ring, true, icon);
  EXPECT_EQ(gfx::Rect(7, 8, 26, 26), ring->bounds());
  EXPECT_TRUE(ring->GetVisible());
  EXPECT_LT(ring->GetValue(), 0);
  UpdateSidebarTabLoadingBar(ring, false, icon);
  EXPECT_FALSE(ring->GetVisible());
  EXPECT_GE(ring->GetValue(), 0);

  gfx::Animation::SetPrefersReducedMotionForTesting(true);
  const gfx::Rect saved(48, 9, 24, 24);
  UpdateSidebarTabLoadingBar(ring, true, saved);
  EXPECT_TRUE(ring->GetVisible());
  EXPECT_GE(ring->GetValue(), 0);
  EXPECT_EQ(saved.CenterPoint(), ring->bounds().CenterPoint());
  EXPECT_EQ(gfx::Size(28, 28), ring->size());
  EXPECT_TRUE(ring->GetViewAccessibility().GetValue().empty());
  gfx::Canvas canvas(ring->size(), 1.0f, /*is_opaque=*/false);
  ring->OnPaint(&canvas);
  const SkBitmap pixels = canvas.GetBitmap();
  int painted = 0;
  for (int y = 0; y < pixels.height(); ++y) {
    for (int x = 0; x < pixels.width(); ++x) {
      if (SkColorGetA(pixels.getColor(x, y))) {
        ++painted;
        EXPECT_FALSE(gfx::Rect(6, 6, 14, 14).Contains(x, y));
      }
    }
  }
  EXPECT_GT(painted, 0);
  UpdateSidebarTabLoadingBar(ring, true, gfx::Rect());
  EXPECT_FALSE(ring->GetVisible());
  gfx::Animation::SetPrefersReducedMotionForTesting(reduced);
}

TEST_F(SidebarTabDensityTest, SavedRemoteAndSplitRowsShareSemanticHeight) {
  EXPECT_EQ(42, visual_style::kSidebarTabRowHeight);
  EXPECT_EQ(visual_style::kSidebarTabRowHeight, SidebarTreeRowView::kRowHeight);

  RemoteTabRowModel remote_model;
  remote_model.tab.id = base::Uuid::GenerateRandomV4();
  remote_model.tab.device_id = base::Uuid::GenerateRandomV4();
  remote_model.tab.session_id = base::Uuid::GenerateRandomV4();
  remote_model.tab.url = "https://example.test/remote";
  remote_model.tab.title = "Remote tab";
  remote_model.device_name = u"Remote Mac";
  remote_model.relative_activity = u"Now";
  remote_model.remote_status = u"Online";
  std::unique_ptr<views::View> remote_row =
      CreateRemoteTabRowView(std::move(remote_model), {});
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            remote_row->GetPreferredSize().height());

  // A side-by-side split row keeps the standard height. The composite view
  // itself requires real runtime tab rows (CHECKed), so check its layout.
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            GetSplitRowPreferredHeight(
                2,
                split_tabs::SplitTabVisualData(
                    split_tabs::SplitTabLayout::kSideBySide),
                visual_style::kSidebarTabRowHeight));
}

TEST_F(SidebarTabDensityTest, RemoteTabRowAlignsDeviceIconInTrailingSlot) {
  RemoteTabRowModel remote_model;
  remote_model.tab.id = base::Uuid::GenerateRandomV4();
  remote_model.tab.device_id = base::Uuid::GenerateRandomV4();
  remote_model.tab.url = "https://example.test/remote-temp";
  remote_model.tab.title = "Remote temporary tab with a long title";
  remote_model.device_type = sync::DeviceType::kMacDesktop;
  remote_model.device_name = u"Other Mac";
  std::unique_ptr<views::View> remote_row =
      CreateRemoteTabRowView(std::move(remote_model), {});

  const int row_width = 240;
  const int row_height = visual_style::kSidebarTabRowHeight;
  remote_row->SetBounds(0, 0, row_width, row_height);
  views::test::RunScheduledLayout(remote_row.get());

  views::Label* title = nullptr;
  views::ImageView* device_icon = nullptr;
  for (views::View* child : remote_row->children()) {
    if (auto* label = views::AsViewClass<views::Label>(child)) {
      title = label;
    } else if (auto* image = views::AsViewClass<views::ImageView>(child)) {
      // Children order is favicon_, fallback_, title_, device_.
      device_icon = image;
    }
  }
  ASSERT_TRUE(title);
  ASSERT_TRUE(device_icon);
  const SidebarTabTrailingLayout trailing = GetSidebarTabTrailingLayout(
      row_width, row_height, /*has_media_indicator=*/false,
      /*overlay_hover_action=*/false);
  EXPECT_GE(device_icon->x(), trailing.hover_action.x());
  EXPECT_LE(device_icon->bounds().right(), trailing.hover_action.right());
  EXPECT_LE(title->bounds().right(), trailing.hover_action.x());
  EXPECT_FALSE(title->bounds().Intersects(device_icon->bounds()));
}

TEST_F(SidebarTabDensityTest, RemoteActivityOnlyPaintsTrailingDot) {
  RemoteTabRowModel model;
  model.tab.id = base::Uuid::GenerateRandomV4();
  model.tab.device_id = base::Uuid::GenerateRandomV4();
  model.tab.url = "https://example.test/remote";
  model.tab.title = "Remote";
  auto idle = CreateRemoteTabRowView(model, {});
  model.selected_elsewhere = true;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* row = widget->SetContentsView(
      CreateRemoteTabRowView(std::move(model), {}));
  row->SetBounds(0, 0, 240, visual_style::kSidebarTabRowHeight);
  ASSERT_TRUE(row->GetBorder());
  EXPECT_EQ(idle->GetInsets(), row->GetInsets());
  gfx::Canvas canvas(row->size(), 1.0f, /*is_opaque=*/false);
  row->GetBorder()->Paint(*row, &canvas);
  const SkBitmap pixels = canvas.GetBitmap();
  const int cx = row->GetMirroredXInView(row->width() - 10);
  const int cy = row->height() / 2;
  EXPECT_GT(SkColorGetA(pixels.getColor(cx, cy)), 0u);
  for (int y = 0; y < pixels.height(); ++y) {
    for (int x = 0; x < pixels.width(); ++x) {
      if (SkColorGetA(pixels.getColor(x, y)) != 0) {
        ASSERT_TRUE(gfx::Rect(cx - 2, cy - 2, 4, 4).Contains(x, y));
      }
    }
  }
  // Runtime rows paint the unread badge over the border. Require a clear
  // pixel between the two markers, even when the displayed count is capped.
  const auto trailing = GetSidebarTabTrailingLayout(
      row->width(), row->height(), /*has_media_indicator=*/true,
      /*overlay_hover_action=*/false);
  internal::PaintUnreadTabBadge(&canvas, *row,
                                row->GetMirroredRect(trailing.hover_action),
                                u"99+");
  const auto combined = canvas.GetBitmap();
  const int gap = row->GetMirroredXInView(row->width() - 13);
  EXPECT_EQ(0u, SkColorGetA(combined.getColor(gap, cy)));
  EXPECT_GT(SkColorGetA(combined.getColor(cx, cy)), 0u);

  row->SetBounds(0, 0, 56, 32);
  gfx::Canvas narrow(row->size(), 1.0f, /*is_opaque=*/false);
  row->GetBorder()->Paint(*row, &narrow);
  const auto compact = GetSidebarTabTrailingLayout(56, 32, true, true);
  internal::PaintUnreadTabBadge(&narrow, *row,
                                row->GetMirroredRect(compact.hover_action),
                                u"99+");
  const auto split = narrow.GetBitmap();
  const int sx = row->GetMirroredXInView(row->width() - 10);
  EXPECT_GT(SkColorGetA(split.getColor(sx, 5)), 0u);
  EXPECT_EQ(0u, SkColorGetA(split.getColor(sx, 7)));
  EXPECT_GT(SkColorGetA(split.getColor(sx, 16)), 0u);
}

TEST_F(SidebarTabDensityTest, SelectionSlideRespectsMotionAndRowLifetime) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 280, 300));
  auto* list = widget->SetContentsView(std::make_unique<views::View>());
  auto* first = list->AddChildView(std::make_unique<views::View>());
  auto* second = list->AddChildView(std::make_unique<views::View>());
  first->SetBounds(0, 0, 220, 42);
  second->SetBounds(0, 42, 220, 42);
  widget->Show();
  SidebarSelectionSlide slide(*list);
  slide.Move(first, second, /*enabled=*/false);
  EXPECT_FALSE(slide.IsMovingTo(second));
  slide.Move(first, second, /*enabled=*/true);
  EXPECT_FALSE(slide.IsMovingTo(first));
  slide.Move(second, second, /*enabled=*/false);
  EXPECT_FALSE(slide.IsMovingTo(second));
  slide.Move(first, second, /*enabled=*/true);
  second->SetBounds(0, 84, 220, 42);
  EXPECT_FALSE(slide.IsMovingTo(second));
  list->RemoveChildViewT(second).reset();
  slide.Move(nullptr, first, /*enabled=*/true);
  EXPECT_FALSE(slide.IsMovingTo(first));
}

TEST_F(SidebarTabDensityTest, SavedToOpenSectionSpacingStaysCompactAcrossDensities) {
  // Keep the permanent root-append drop strip compact below saved rows while
  // preserving room for the 8dp insertion ring and the full-row empty state.
  EXPECT_GT(SidebarTreeView::kRootAppendDropHeight,
            SidebarTreeView::kInsertionRingDiameter);
  EXPECT_LT(SidebarTreeView::kRootAppendDropHeight,
            SidebarTreeRowView::kRowHeight / 2);
  EXPECT_EQ(SidebarTreeRowView::kRowHeight,
            SidebarTreeView::kEmptyRootDropHeight);

  const auto compact =
      appearance::GetSidebarDensityMetrics(appearance::SidebarDensity::kCompact);
  const auto standard = appearance::GetSidebarDensityMetrics(
      appearance::SidebarDensity::kStandard);
  const auto comfortable = appearance::GetSidebarDensityMetrics(
      appearance::SidebarDensity::kComfortable);
  EXPECT_LT(compact.section_divider_height, standard.section_divider_height);
  EXPECT_LT(standard.section_divider_height,
            comfortable.section_divider_height);
  EXPECT_EQ(visual_style::kSidebarSectionDividerHeight,
            standard.section_divider_height);
}

TEST_F(SidebarTabDensityTest,
       OpenTabRowAndRemoteTabRowAlignOriginIconIdentically) {
  const int row_width = 240;
  const int row_height = visual_style::kSidebarTabRowHeight;

  RemoteTabRowModel remote_model;
  remote_model.tab.id = base::Uuid::GenerateRandomV4();
  remote_model.tab.tree_node_id = remote_model.tab.id;
  remote_model.tab.device_id = base::Uuid::GenerateRandomV4();
  remote_model.tab.url = "https://example.test/remote-temp";
  remote_model.tab.title = "Waybound Map";
  remote_model.device_type = sync::DeviceType::kMacDesktop;
  std::unique_ptr<views::View> remote_row =
      CreateRemoteTabRowView(std::move(remote_model), {});
  remote_row->SetBounds(0, 0, row_width, row_height);
  views::test::RunScheduledLayout(remote_row.get());

  views::ImageView* remote_device_icon = nullptr;
  for (views::View* child : remote_row->children()) {
    if (auto* image = views::AsViewClass<views::ImageView>(child)) {
      remote_device_icon = image;
    }
  }
  ASSERT_TRUE(remote_device_icon);

  tabs::MockTabInterface tab;
  base::WeakPtrFactory<tabs::TabInterface> weak_tab_factory(&tab);
  ON_CALL(tab, GetWeakPtr()).WillByDefault([&weak_tab_factory]() {
    return weak_tab_factory.GetWeakPtr();
  });
  ON_CALL(tab, GetTitle())
      .WillByDefault(testing::Return(std::u16string(u"Web Developer Extension")));
  ON_CALL(tab, GetContents()).WillByDefault(testing::Return(nullptr));

  const ui::ImageModel origin_badge = ui::ImageModel::FromVectorIcon(
      vector_icons::kDesktopWindowsIcon, visual_style::kMutedText, 15);
  std::unique_ptr<views::View> open_row = CreateOpenTabRowView(
      &tab, /*saved_node_id=*/std::nullopt, /*favicon=*/ui::ImageModel(),
      /*media_alert=*/std::nullopt, u"Temporärer Tab von MacBook",
      /*active=*/true, /*sleeping=*/false, /*drag_enabled=*/true,
      base::DoNothing(), base::DoNothing(),
      base::BindRepeating([](base::WeakPtr<tabs::TabInterface>) {
        return std::vector<gfx::ImageSkia>();
      }),
      base::DoNothing(), base::DoNothing(), base::DoNothing(),
      base::DoNothing(),
      base::BindRepeating([](std::optional<base::Uuid>, std::optional<int>,
                             base::WeakPtr<tabs::TabInterface>,
                             OpenTabDropPosition) { return false; }),
      base::BindRepeating([](std::optional<base::Uuid>, std::optional<int>,
                             base::WeakPtr<tabs::TabInterface>,
                             OpenTabDropPosition) { return false; }),
      /*context_menu_controller=*/nullptr, origin_badge, /*bookmarked=*/false,
      /*selection_callback=*/{}, /*show_unread_badge=*/false);
  open_row->SetBounds(0, 0, row_width, row_height);
  views::test::RunScheduledLayout(open_row.get());

  // Children include favicon_, bookmark_indicator_, media_indicator_,
  // origin_badge_view_; origin_badge_view_ is the last ImageView child.
  views::ImageView* open_origin_icon = nullptr;
  for (views::View* child : open_row->children()) {
    if (auto* image = views::AsViewClass<views::ImageView>(child)) {
      open_origin_icon = image;
    }
  }
  ASSERT_TRUE(open_origin_icon);
  EXPECT_TRUE(open_origin_icon->GetVisible());
  // Opened remote tab's monitor icon aligns identically with RemoteTabRowView's
  // monitor icon inside trailing.hover_action, not shifted left by 26dp.
  EXPECT_EQ(remote_device_icon->bounds(), open_origin_icon->bounds());

  // Hover reveals the close button in trailing.hover_action and hides the
  // resting origin badge cleanly without horizontal shift; exit restores it.
  ui::MouseEvent enter(ui::EventType::kMouseEntered, gfx::Point(10, 10),
                       gfx::Point(10, 10), base::TimeTicks::Now(), ui::EF_NONE,
                       ui::EF_NONE);
  open_row->OnMouseEntered(enter);
  EXPECT_FALSE(open_origin_icon->GetVisible());
  ui::MouseEvent exit(ui::EventType::kMouseExited, gfx::Point(-1, -1),
                      gfx::Point(-1, -1), base::TimeTicks::Now(), ui::EF_NONE,
                      ui::EF_NONE);
  open_row->OnMouseExited(exit);
  EXPECT_TRUE(open_origin_icon->GetVisible());

  // Multi-selection check badge owns the trailing slot while selected.
  SetOpenTabMultiSelected(open_row.get(), /*active=*/true, /*selected=*/true);
  EXPECT_FALSE(open_origin_icon->GetVisible());
  SetOpenTabMultiSelected(open_row.get(), /*active=*/false, /*selected=*/false);
  EXPECT_TRUE(open_origin_icon->GetVisible());
}

TEST_F(SidebarTabDensityTest,
       RemoteTabRowCmdAndShiftClickSelectWithoutOpeningAndDeleteKeyRoutes) {
  int opened_count = 0;
  int select_count = 0;
  int deleted_count = 0;
  int cleared_count = 0;

  RemoteTabRowModel model;
  model.tab.id = base::Uuid::GenerateRandomV4();
  model.tab.tree_node_id = model.tab.id;
  model.tab.device_id = base::Uuid::GenerateRandomV4();
  model.tab.url = "https://example.test/remote";
  model.tab.title = "Remote Tab";
  model.device_type = sync::DeviceType::kMacDesktop;

  RemoteTabRowActions actions;
  actions.open_here = base::BindRepeating(
      [](int* count, sync::RemoteTabRecord) { ++(*count); }, &opened_count);
  actions.select = base::BindRepeating(
      [](int* count, const sync::RemoteTabRecord&, const ui::MouseEvent& e) {
        if (e.IsCommandDown() || e.IsShiftDown()) {
          ++(*count);
          return true;
        }
        return false;
      },
      &select_count);
  actions.delete_tab = base::BindRepeating(
      [](int* count, const sync::RemoteTabRecord&) { ++(*count); },
      &deleted_count);
  actions.clear_multi_selection = base::BindRepeating(
      [](int* count) { ++(*count); }, &cleared_count);

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, visual_style::kSidebarTabRowHeight));
  views::View* const row = widget->SetContentsView(
      CreateRemoteTabRowView(std::move(model), std::move(actions)));
  row->SetBounds(0, 0, 240, visual_style::kSidebarTabRowHeight);
  views::test::RunScheduledLayout(row);

  auto click_with_flags = [&](int flags) {
    const gfx::Point center = row->GetLocalBounds().CenterPoint();
    ui::MouseEvent press(ui::EventType::kMousePressed, center, center,
                         base::TimeTicks::Now(),
                         ui::EF_LEFT_MOUSE_BUTTON | flags,
                         ui::EF_LEFT_MOUSE_BUTTON);
    ui::MouseEvent release(ui::EventType::kMouseReleased, center, center,
                           base::TimeTicks::Now(),
                           ui::EF_LEFT_MOUSE_BUTTON | flags,
                           ui::EF_LEFT_MOUSE_BUTTON);
    row->OnMousePressed(press);
    row->OnMouseReleased(release);
  };

  click_with_flags(ui::EF_COMMAND_DOWN);
  click_with_flags(ui::EF_SHIFT_DOWN);
  EXPECT_EQ(2, select_count);
  EXPECT_EQ(0, opened_count);

  // Multi-selection hides the device icon so the check badge paints cleanly.
  views::ImageView* device_icon = nullptr;
  for (views::View* child : row->children()) {
    if (auto* image = views::AsViewClass<views::ImageView>(child)) {
      device_icon = image;
    }
  }
  ASSERT_TRUE(device_icon);
  EXPECT_TRUE(device_icon->GetVisible());
  SetRemoteTabMultiSelected(row, /*active=*/true, /*selected=*/true);
  EXPECT_FALSE(device_icon->GetVisible());
  ui::AXNodeData ax_data;
  row->GetViewAccessibility().GetAccessibleNodeData(&ax_data);
  EXPECT_TRUE(ax_data.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));

  // Escape clears active multi-selection; Backspace/Delete trigger delete_tab.
  EXPECT_TRUE(row->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE)));
  EXPECT_EQ(1, cleared_count);
  SetRemoteTabMultiSelected(row, /*active=*/false, /*selected=*/false);
  EXPECT_TRUE(device_icon->GetVisible());

  EXPECT_TRUE(row->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_TRUE(row->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DELETE, ui::EF_NONE)));
  EXPECT_EQ(2, deleted_count);

  // Plain click opens normally.
  click_with_flags(ui::EF_NONE);
  EXPECT_EQ(1, opened_count);
}

TEST_F(SidebarTabDensityTest,
       RemoteTabRowWithoutDeleteActionIgnoresDeleteKeysInSearchMode) {
  int opened_count = 0;
  RemoteTabRowModel model;
  model.tab.id = base::Uuid::GenerateRandomV4();
  model.tab.tree_node_id = model.tab.id;
  model.tab.device_id = base::Uuid::GenerateRandomV4();
  model.tab.url = "https://example.test/search-hit";
  model.tab.title = "Search Hit";
  model.device_type = sync::DeviceType::kMacDesktop;

  RemoteTabRowActions actions;
  actions.open_here = base::BindRepeating(
      [](int* count, sync::RemoteTabRecord) { ++(*count); }, &opened_count);
  // In search mode, the host leaves actions.delete_tab unset.

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, visual_style::kSidebarTabRowHeight));
  views::View* const row = widget->SetContentsView(
      CreateRemoteTabRowView(std::move(model), std::move(actions)));
  row->SetBounds(0, 0, 240, visual_style::kSidebarTabRowHeight);
  views::test::RunScheduledLayout(row);

  EXPECT_FALSE(row->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_FALSE(row->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DELETE, ui::EF_NONE)));
  EXPECT_EQ(0, opened_count);
}

TEST_F(SidebarTabDensityTest,
       UpdateOpenTabRowsActiveStateUpdatesRowsAndSplitPanesInPlace) {
  auto make_tab = [](tabs::MockTabInterface& tab,
                     base::WeakPtrFactory<tabs::TabInterface>& weak_factory,
                     const std::u16string& title) {
    ON_CALL(tab, GetWeakPtr()).WillByDefault([&weak_factory]() {
      return weak_factory.GetWeakPtr();
    });
    ON_CALL(tab, GetTitle()).WillByDefault(testing::Return(title));
    ON_CALL(tab, GetContents()).WillByDefault(testing::Return(nullptr));
  };
  tabs::MockTabInterface tab_a;
  tabs::MockTabInterface tab_b;
  tabs::MockTabInterface tab_c;
  base::WeakPtrFactory<tabs::TabInterface> weak_a(&tab_a);
  base::WeakPtrFactory<tabs::TabInterface> weak_b(&tab_b);
  base::WeakPtrFactory<tabs::TabInterface> weak_c(&tab_c);
  make_tab(tab_a, weak_a, u"Alpha");
  make_tab(tab_b, weak_b, u"Beta");
  make_tab(tab_c, weak_c, u"Gamma");

  auto make_row = [](tabs::TabInterface* tab, bool active) {
    return CreateOpenTabRowView(
        tab, /*saved_node_id=*/std::nullopt, /*favicon=*/ui::ImageModel(),
        /*media_alert=*/std::nullopt, std::u16string(), active,
        /*sleeping=*/false, /*drag_enabled=*/true, base::DoNothing(),
        base::DoNothing(),
        base::BindRepeating([](base::WeakPtr<tabs::TabInterface>) {
          return std::vector<gfx::ImageSkia>();
        }),
        base::DoNothing(), base::DoNothing(), base::DoNothing(),
        base::DoNothing(),
        base::BindRepeating([](std::optional<base::Uuid>, std::optional<int>,
                               base::WeakPtr<tabs::TabInterface>,
                               OpenTabDropPosition) { return false; }),
        base::BindRepeating([](std::optional<base::Uuid>, std::optional<int>,
                               base::WeakPtr<tabs::TabInterface>,
                               OpenTabDropPosition) { return false; }),
        /*context_menu_controller=*/nullptr);
  };

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 120));
  views::View* const container =
      widget->SetContentsView(std::make_unique<views::View>());
  appearance::SetSidebarWorkspaceAccentForView(
      container, SkColorSetRGB(0x22, 0x88, 0xee), /*high_contrast=*/false);

  views::View* const row_a = container->AddChildView(make_row(&tab_a, true));
  std::vector<std::unique_ptr<views::View>> split_panes;
  split_panes.push_back(make_row(&tab_b, false));
  split_panes.push_back(make_row(&tab_c, false));
  views::View* const row_b = split_panes[0].get();
  views::View* const row_c = split_panes[1].get();
  views::View* const split_row =
      container->AddChildView(CreateOpenTabSplitRowView(
          std::move(split_panes),
          split_tabs::SplitTabVisualData(
              split_tabs::SplitTabLayout::kSideBySide)));

  ASSERT_TRUE(IsOpenTabRowActive(row_a));
  ASSERT_TRUE(row_a->GetBackground());
  ASSERT_FALSE(IsOpenTabRowActive(row_b));
  ASSERT_FALSE(IsOpenTabRowActive(row_c));

  // Switch active tab into a split pane without removing/rebuilding any view.
  UpdateOpenTabRowsActiveState(container, &tab_b);
  EXPECT_EQ(2u, container->children().size());
  EXPECT_EQ(row_a, container->children()[0]);
  EXPECT_EQ(split_row, container->children()[1]);
  EXPECT_FALSE(IsOpenTabRowActive(row_a));
  EXPECT_EQ(nullptr, row_a->GetBackground());
  EXPECT_TRUE(IsOpenTabRowActive(row_b));
  EXPECT_FALSE(IsOpenTabRowActive(row_c));

  ui::AXNodeData ax_a;
  ui::AXNodeData ax_b;
  row_a->GetViewAccessibility().GetAccessibleNodeData(&ax_a);
  row_b->GetViewAccessibility().GetAccessibleNodeData(&ax_b);
  EXPECT_FALSE(ax_a.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));
  EXPECT_TRUE(ax_b.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));

  // Switching back restores the Workspace active pill background in place.
  UpdateOpenTabRowsActiveState(container, &tab_a);
  EXPECT_TRUE(IsOpenTabRowActive(row_a));
  EXPECT_NE(nullptr, row_a->GetBackground());
  EXPECT_FALSE(IsOpenTabRowActive(row_b));
}

TEST_F(SidebarTabDensityTest, RemoteSplitIsOneRemoteRowWithPanesSideBySide) {
  std::vector<std::unique_ptr<views::View>> panes;
  for (const char* title : {"Left", "Right"}) {
    RemoteTabRowModel model;
    model.tab.id = base::Uuid::GenerateRandomV4();
    model.tab.url = "https://example.com/";
    model.tab.title = title;
    panes.push_back(CreateRemoteTabRowView(std::move(model), {}));
  }
  views::View* const left = panes[0].get();
  views::View* const right = panes[1].get();
  EXPECT_TRUE(IsRemoteTemporaryRow(left));
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 120));
  views::View* const container =
      widget->SetContentsView(std::make_unique<views::View>());
  views::View* const split = container->AddChildView(CreateOpenTabSplitRowView(
      std::move(panes), split_tabs::SplitTabVisualData(
                            split_tabs::SplitTabLayout::kSideBySide)));
  split->SetBounds(0, 0, 240, 32);
  views::test::RunScheduledLayout(split);

  EXPECT_TRUE(IsRemoteTemporaryRow(split));
  EXPECT_FALSE(IsRemoteTemporaryRow(container));
  EXPECT_EQ(left->y(), right->y());
  EXPECT_LE(left->bounds().right(), right->x());
  EXPECT_GT(right->width(), 0);
}

}  // namespace
}  // namespace ahoi::sidebar
