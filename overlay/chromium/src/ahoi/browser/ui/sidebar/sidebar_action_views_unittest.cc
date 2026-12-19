// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_state.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_view.h"
#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/sidebar/sidebar_favorites_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_workspace_header_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/test/bind.h"
#include "base/uuid.h"
#include "components/vector_icons/vector_icons.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/label.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/controls/separator.h"
#include "ui/views/paint_info.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

class SidebarActionViewsTest : public views::ViewsTestBase {};

TEST_F(SidebarActionViewsTest, HeaderActionIsSquareSemanticButton) {
  const std::u16string accessible_name = u"Sidebar ausblenden";
  std::unique_ptr<views::View> button = CreateSidebarHeaderActionButton(
      base::BindRepeating([](const ui::Event&) {}), vector_icons::kCloseIcon,
      accessible_name);

  EXPECT_EQ(gfx::Size(visual_style::kSidebarHeaderActionSize,
                      visual_style::kSidebarHeaderActionSize),
            button->GetPreferredSize());
  EXPECT_EQ(nullptr, button->GetBorder());

  ui::AXNodeData accessibility;
  button->GetViewAccessibility().GetAccessibleNodeData(&accessibility);
  EXPECT_EQ(ax::mojom::Role::kButton, accessibility.role);
  EXPECT_EQ(accessible_name, accessibility.GetString16Attribute(
                                 ax::mojom::StringAttribute::kName));
}

TEST_F(SidebarActionViewsTest, HeaderActionTogglePublishesCheckedState) {
  std::unique_ptr<views::View> button = CreateSidebarHeaderActionButton(
      base::BindRepeating([](const ui::Event&) {}),
      vector_icons::kCloseIcon, u"Schwebende Sidebar");

  SetSidebarHeaderActionToggleState(button.get(), false);
  ui::AXNodeData docked_accessibility;
  button->GetViewAccessibility().GetAccessibleNodeData(
      &docked_accessibility);
  EXPECT_EQ(ax::mojom::Role::kToggleButton, docked_accessibility.role);
  EXPECT_EQ(ax::mojom::CheckedState::kFalse,
            docked_accessibility.GetCheckedState());

  SetSidebarHeaderActionToggleState(button.get(), true);
  ui::AXNodeData floating_accessibility;
  button->GetViewAccessibility().GetAccessibleNodeData(
      &floating_accessibility);
  EXPECT_EQ(ax::mojom::Role::kToggleButton, floating_accessibility.role);
  EXPECT_EQ(ax::mojom::CheckedState::kTrue,
            floating_accessibility.GetCheckedState());
}

TEST_F(SidebarActionViewsTest, SectionDividerUsesCompactSemanticGeometry) {
  const std::u16string action_name = u"Alle entfernen";
  std::unique_ptr<views::View> divider = CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), action_name);

  EXPECT_EQ(gfx::Size(0, visual_style::kSidebarSectionDividerHeight),
            divider->GetPreferredSize());
  ASSERT_EQ(2u, divider->children().size());
  views::View* hairline = divider->children()[0];
  ASSERT_NE(nullptr, hairline);
  EXPECT_EQ(nullptr, views::AsViewClass<views::Separator>(hairline));
  EXPECT_TRUE(hairline->GetViewAccessibility().GetIsIgnored());
  auto* action = views::AsViewClass<views::LabelButton>(divider->children()[1]);
  ASSERT_NE(nullptr, action);
  EXPECT_EQ(action_name, action->GetText());
  EXPECT_EQ(gfx::Insets::VH(
                visual_style::kSidebarSectionDividerActionVerticalInset,
                visual_style::kSidebarSectionDividerActionHorizontalInset),
            action->GetInsets());
  EXPECT_EQ(nullptr, action->GetBackground());
  ASSERT_NE(nullptr, action->layer());
  EXPECT_FLOAT_EQ(visual_style::kSidebarSectionDividerActionRestingOpacity,
                  action->layer()->opacity());
  action->SetState(views::Button::STATE_HOVERED);
  EXPECT_NE(nullptr, action->GetBackground());
  EXPECT_FLOAT_EQ(1.0f, action->layer()->opacity());
  action->SetState(views::Button::STATE_NORMAL);
  EXPECT_EQ(nullptr, action->GetBackground());
  EXPECT_FLOAT_EQ(visual_style::kSidebarSectionDividerActionRestingOpacity,
                  action->layer()->opacity());
  const std::optional<ui::ImageModel> icon =
      action->GetImageModel(views::Button::STATE_NORMAL);
  ASSERT_TRUE(icon.has_value());
  EXPECT_FALSE(icon->IsEmpty());
  EXPECT_EQ(action_name, action->GetRenderedTooltipText(gfx::Point()));
}

TEST_F(SidebarActionViewsTest, SectionDividerAdaptsHeightToSidebarDensity) {
  views::View root;
  views::View* hairline_divider =
      root.AddChildView(CreateSidebarSectionDivider(
          base::BindRepeating([](const ui::Event&) {}), u"Alle schließen"));
  views::View* titled_divider = root.AddChildView(CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), u"Alle schließen",
      u"Offene Tabs"));

  for (const auto density : {appearance::SidebarDensity::kCompact,
                             appearance::SidebarDensity::kStandard,
                             appearance::SidebarDensity::kComfortable}) {
    appearance::SetSidebarDensityForView(&root, density);
    const auto metrics = appearance::GetSidebarDensityMetrics(density);
    EXPECT_EQ(metrics.section_divider_height,
              hairline_divider->GetPreferredSize().height());
    EXPECT_EQ(metrics.section_divider_height -
                  visual_style::kSidebarSectionDividerBottomInset,
              titled_divider->GetPreferredSize().height());
  }
}

TEST_F(SidebarActionViewsTest, SectionDividerHairlinePaintsSubtleFadedStroke) {
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 260, 48));
  views::View* divider = widget->SetContentsView(CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), u"Alle schließen"));
  widget->Show();
  views::test::RunScheduledLayout(widget.get());

  ASSERT_EQ(2u, divider->children().size());
  views::View* hairline = divider->children()[0];
  const gfx::Rect hairline_bounds = hairline->bounds();
  ASSERT_GT(hairline_bounds.width(), 40);
  ASSERT_GT(hairline_bounds.height(), 0);

  constexpr int kScale = 2;
  SkBitmap bitmap;
  divider->Paint(views::PaintInfo::CreateRootPaintInfo(
      ui::CanvasPainter(&bitmap, divider->size(), static_cast<float>(kScale),
                        SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
          .context(),
      divider->size()));
  const int px_left = hairline_bounds.x() * kScale;
  const int px_right = hairline_bounds.right() * kScale - 1;
  const int px_mid = (px_left + px_right) / 2;
  const int py_top = hairline_bounds.y() * kScale;
  const int py_bottom = hairline_bounds.bottom() * kScale;
  ASSERT_GT(px_right, px_left);
  ASSERT_LE(px_right, bitmap.width() - 1);
  ASSERT_LE(py_bottom, bitmap.height());

  auto max_column_alpha = [&](int x) {
    SkAlpha peak = 0;
    for (int y = py_top; y < py_bottom; ++y) {
      peak = std::max(
          peak, static_cast<SkAlpha>(SkColorGetA(bitmap.getColor(x, y))));
    }
    return peak;
  };
  const SkAlpha center_alpha = max_column_alpha(px_mid);
  const SkAlpha leading_alpha = max_column_alpha(px_left);
  const SkAlpha trailing_alpha = max_column_alpha(px_right);
  // Translucent hairline rather than a harsh full-opacity white/solid bar.
  EXPECT_GT(center_alpha, 0u);
  EXPECT_LT(center_alpha, 80u);
  EXPECT_LT(leading_alpha, center_alpha);
  EXPECT_LT(trailing_alpha, center_alpha);

  // At 2x scale, only one physical pixel row carries the hairline stroke.
  int painted_rows = 0;
  for (int y = py_top; y < py_bottom; ++y) {
    if (SkColorGetA(bitmap.getColor(px_mid, y)) > 0) {
      ++painted_rows;
    }
  }
  EXPECT_EQ(1, painted_rows);
}

TEST_F(SidebarActionViewsTest, SectionDividerTakesItsOwnTooltip) {
  std::unique_ptr<views::View> divider = CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), u"Alle schließen",
      std::u16string(), u"Alle nicht angehefteten Tabs schließen");
  auto* action = views::AsViewClass<views::LabelButton>(divider->children()[1]);
  ASSERT_NE(nullptr, action);
  EXPECT_EQ(u"Alle nicht angehefteten Tabs schließen",
            action->GetRenderedTooltipText(gfx::Point()));
}

// Default sidebar: 212 content width, one search action and the two
// presentation actions that the selector's menu also offers.
WorkspaceHeaderMetrics DefaultHeaderMetrics(int selector_width) {
  return {.available_width = 212,
          .selector_width = selector_width,
          .essential_actions = 1,
          .collapsible_actions = 2,
          .action_width = visual_style::kSidebarHeaderActionSize,
          .action_spacing = visual_style::kSidebarHeaderActionSpacing,
          .selector_spacing = visual_style::kSidebarFooterSpacing};
}

TEST_F(SidebarActionViewsTest, WorkspaceHeaderGivesTheNameRoomFirst) {
  // A short name fits beside every action.
  EXPECT_EQ((WorkspaceHeaderPlan{0, true}),
            PlanWorkspaceHeader(DefaultHeaderMetrics(80)));
  // Then the first collapsible action moves into the menu...
  EXPECT_EQ((WorkspaceHeaderPlan{1, true}),
            PlanWorkspaceHeader(DefaultHeaderMetrics(120)));
  // ...then the second collapsible action; search always stays.
  EXPECT_EQ((WorkspaceHeaderPlan{2, true}),
            PlanWorkspaceHeader(DefaultHeaderMetrics(160)));
  // Only a name wider than all that elides, in the most compact row.
  EXPECT_EQ((WorkspaceHeaderPlan{2, false}),
            PlanWorkspaceHeader(DefaultHeaderMetrics(400)));
}

TEST_F(SidebarActionViewsTest, WorkspaceHeaderWithoutCollapsibleActions) {
  WorkspaceHeaderMetrics metrics = DefaultHeaderMetrics(150);
  metrics.collapsible_actions = 0;
  EXPECT_EQ((WorkspaceHeaderPlan{0, true}), PlanWorkspaceHeader(metrics));
  metrics.selector_width = 300;
  EXPECT_EQ((WorkspaceHeaderPlan{0, false}), PlanWorkspaceHeader(metrics));
}

TEST_F(SidebarActionViewsTest, WorkspaceHeaderLaysOutTheFullName) {
  SidebarWorkspaceHeaderView header;
  auto* host = header.AddChildView(std::make_unique<views::View>());
  views::Button* const selector = host->AddChildView(
      CreateWorkspaceSelectorButton(views::Button::PressedCallback()));
  const auto add_action = [&header]() {
    return header.AddChildView(CreateSidebarHeaderActionButton(
        base::BindRepeating([](const ui::Event&) {}),
        vector_icons::kCloseIcon, u"Aktion"));
  };
  add_action();
  views::View* const floating = add_action();
  views::View* const hide = add_action();
  header.SetSelector(host, selector);
  header.MarkCollapsibleAction(floating);
  header.MarkCollapsibleAction(hide);

  // A wide sidebar fits a short name beside every action.
  SetWorkspaceSelectorPresentation(selector, u"Ahoi", u"A", std::nullopt);
  header.SetBounds(0, 0, 320, visual_style::kSidebarActionCellHeight);
  views::test::RunScheduledLayout(&header);
  EXPECT_TRUE(header.plan_for_testing().name_fits);
  EXPECT_TRUE(floating->GetVisible());
  EXPECT_TRUE(hide->GetVisible());
  EXPECT_GE(host->width(), GetWorkspaceSelectorPreferredWidth(selector));
  EXPECT_TRUE(selector->GetTooltipText().empty());

  const std::u16string long_name =
      u"Kundenprojekte und Recherche für das gesamte Jahr 2026";
  SetWorkspaceSelectorPresentation(selector, long_name, u"K", std::nullopt);
  views::test::RunScheduledLayout(&header);
  EXPECT_FALSE(header.plan_for_testing().name_fits);
  EXPECT_FALSE(floating->GetVisible());
  EXPECT_FALSE(hide->GetVisible());
  // The elided name stays available as tooltip and accessible name.
  EXPECT_EQ(long_name, selector->GetTooltipText());
  ui::AXNodeData accessibility;
  selector->GetViewAccessibility().GetAccessibleNodeData(&accessibility);
  EXPECT_NE(std::u16string::npos,
            accessibility
                .GetString16Attribute(ax::mojom::StringAttribute::kName)
                .find(long_name));
}

TEST_F(SidebarActionViewsTest, WorkspaceRingOnlyOnKeyboardTraversal) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* root = widget->SetContentsView(std::make_unique<views::View>());
  auto* selector = root->AddChildView(
      CreateWorkspaceSelectorButton(views::Button::PressedCallback()));
  widget->Show();
  widget->Activate();
  auto* manager = selector->GetFocusManager();
  auto* ring = views::FocusRing::Get(selector);
  ASSERT_TRUE(manager);
  ASSERT_TRUE(ring);
  using Reason = views::FocusManager::FocusChangeReason;
  for (const auto reason : {Reason::kDirectFocusChange, Reason::kFocusTraversal,
                            Reason::kFocusRestore}) {
    manager->ClearFocus();
    manager->SetFocusedViewWithReason(selector, reason);
    SetWorkspaceSelectorPresentation(selector, u"Voss", u"V", std::nullopt);
    ASSERT_TRUE(selector->HasFocus());
    EXPECT_EQ(reason == Reason::kFocusTraversal, ring->ShouldPaintForTesting());
  }
}

TEST_F(SidebarActionViewsTest, DiscoveryKeepsRingOnlyForKeyboardVisit) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* root = widget->SetContentsView(std::make_unique<views::View>());
  auto* selector = root->AddChildView(
      CreateWorkspaceSelectorButton(views::Button::PressedCallback()));
  auto* field = root->AddChildView(std::make_unique<views::View>());
  field->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  widget->Show();
  widget->Activate();
  auto* manager = selector->GetFocusManager();
  auto* ring = views::FocusRing::Get(selector);
  ASSERT_TRUE(manager);
  ASSERT_TRUE(ring);
  CommandService command_service;
  SidebarDiscoveryModel model(&command_service, nullptr);
  SidebarDiscoveryView discovery(
      &model, std::make_unique<views::View>(),
      base::BindRepeating([](const std::u16string&,
                             const std::vector<SidebarDiscoveryItem>&) {
        return std::set<std::string>();
      }),
      base::BindRepeating(
          [](SidebarDiscoveryView::PrimaryResultAction) { return false; }),
      base::BindRepeating([](const CommandItem&) { return true; }),
      base::BindRepeating([](SessionID) { return true; }),
      base::DoNothing());
  using Reason = views::FocusManager::FocusChangeReason;
  struct Case {
    Reason before;
    bool committed;
    bool pointer;
    bool ring;
  };
  for (const Case c : {Case{Reason::kFocusTraversal, false, false, true},
                       Case{Reason::kFocusTraversal, true, false, false},
                       Case{Reason::kFocusTraversal, false, true, false},
                       Case{Reason::kDirectFocusChange, false, false, false}}) {
    SidebarDiscoveryState state;
    manager->ClearFocus();
    manager->SetFocusedViewWithReason(selector, c.before);
    ASSERT_EQ(c.before, manager->focus_change_reason());
    discovery.set_dismissed_by_pointer(true);
    state.RememberFocus(*selector, discovery);
    EXPECT_FALSE(discovery.dismissed_by_pointer());
    field->RequestFocus();
    ASSERT_TRUE(field->HasFocus());
    discovery.set_dismissed_by_pointer(c.pointer);
    state.RestoreFocus(*selector, c.committed);
    ASSERT_TRUE(selector->HasFocus());
    EXPECT_EQ(c.ring, ring->ShouldPaintForTesting());
  }
}

TEST_F(SidebarActionViewsTest,
       WorkspaceSelectorDropsHeaderDotsAndUsesContrastingBadge) {
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 260, 60));
  views::View* root = widget->SetContentsView(std::make_unique<views::View>());
  views::Button* selector = root->AddChildView(
      CreateWorkspaceSelectorButton(views::Button::PressedCallback()));
  widget->Show();

  // Only badge, title and disclosure icon remain (plus Button's FocusRing); no
  // redundant dot container.
  std::vector<views::View*> content_children;
  for (views::View* child : selector->children()) {
    EXPECT_TRUE(child->children().empty());
    if (!views::IsViewClass<views::FocusRing>(child)) {
      content_children.push_back(child);
    }
  }
  ASSERT_EQ(3u, content_children.size());
  auto* disclosure = views::AsViewClass<views::ImageView>(content_children[2]);
  ASSERT_TRUE(disclosure);

  auto* badge = views::AsViewClass<views::Label>(content_children[0]);
  ASSERT_NE(nullptr, badge);
  for (const SkColor accent :
       {visual_style::kUserAccentViolet, visual_style::kUserAccentRed,
        visual_style::kUserAccentYellow, visual_style::kDefaultAccent}) {
    SetWorkspaceSelectorPresentation(selector, u"Voss", u"V", accent);
    EXPECT_EQ(u"V", badge->GetText());
    EXPECT_FALSE(disclosure->GetImageModel().IsEmpty());
    EXPECT_NE(nullptr, badge->GetBackground());
    EXPECT_NE(nullptr, selector->GetBackground());
    const SkColor expected_fill =
        visual_style::AdaptDefaultAccent(
            accent, color_utils::IsDark(selector->GetColorProvider()->GetColor(
                        visual_style::kChromeSurface)));
    EXPECT_GE(color_utils::GetContrastRatio(badge->GetEnabledColor(),
                                            expected_fill),
              4.5f);
  }

  // Flipping the host's high-contrast property after presentation updates the
  // painted selector surface immediately without another OnThemeChanged().
  selector->SetBounds(0, 0, 220, visual_style::kSidebarActionCellHeight);
  SetWorkspaceSelectorPresentation(selector, u"Voss", u"V",
                                   visual_style::kUserAccentViolet);
  appearance::SetSidebarWorkspaceAccentForView(
      root, visual_style::kUserAccentViolet, /*high_contrast=*/false);
  const auto paint_selector = [&]() {
    SkBitmap bitmap;
    selector->Paint(views::PaintInfo::CreateRootPaintInfo(
        ui::CanvasPainter(&bitmap, selector->size(), /*scale=*/1.0f,
                          SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
            .context(),
        selector->size()));
    return bitmap;
  };
  const SkBitmap normal_bmp = paint_selector();
  appearance::SetSidebarWorkspaceAccentForView(
      root, visual_style::kUserAccentViolet, /*high_contrast=*/true);
  const SkBitmap high_contrast_bmp = paint_selector();
  // Top-center pixel reflects clear resting state vs. chrome in HC,
  // while the top edge matches the interior fill (no perimeter outline stroke).
  EXPECT_NE(normal_bmp.getColor(110, 4), high_contrast_bmp.getColor(110, 4));
  EXPECT_EQ(normal_bmp.getColor(110, 0), normal_bmp.getColor(110, 4));
  // Mouse press does not focus the selector, while keyboard focus keeps an
  // inset themed focus ring.
  EXPECT_FALSE(selector->GetRequestFocusOnPress());
  EXPECT_EQ(views::View::FocusBehavior::ALWAYS, selector->GetFocusBehavior());
  ASSERT_NE(nullptr, views::FocusRing::Get(selector));
  EXPECT_EQ(visual_style::kFocusRing,
            views::FocusRing::Get(selector)->GetColorId());
  EXPECT_FLOAT_EQ(2.0f, views::FocusRing::Get(selector)->GetHaloInset());
}

TEST_F(SidebarActionViewsTest,
       WorkspaceAccentPropagatesAndKeepsDividerHairlineSubtle) {
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 260, 48));
  views::View* host = widget->SetContentsView(std::make_unique<views::View>());
  views::View* divider = host->AddChildView(CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), u"Alle schließen"));
  divider->SetBounds(0, 0, 260, visual_style::kSidebarSectionDividerHeight);
  appearance::SetSidebarWorkspaceAccentForView(
      host, visual_style::kUserAccentViolet, /*high_contrast=*/false);
  widget->Show();
  views::test::RunScheduledLayout(widget.get());

  EXPECT_EQ(visual_style::kUserAccentViolet,
            appearance::GetSidebarWorkspaceAccentForView(divider));
  ASSERT_EQ(2u, divider->children().size());
  views::View* hairline = divider->children()[0];
  const gfx::Rect hairline_bounds = hairline->bounds();
  ASSERT_GT(hairline_bounds.width(), 40);

  constexpr int kScale = 2;
  SkBitmap bitmap;
  divider->Paint(views::PaintInfo::CreateRootPaintInfo(
      ui::CanvasPainter(&bitmap, divider->size(), static_cast<float>(kScale),
                        SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
          .context(),
      divider->size()));
  const int px_mid =
      (hairline_bounds.x() * kScale + hairline_bounds.right() * kScale - 1) / 2;
  SkAlpha center_alpha = 0;
  int painted_rows = 0;
  for (int y = hairline_bounds.y() * kScale;
       y < hairline_bounds.bottom() * kScale; ++y) {
    const SkAlpha alpha = SkColorGetA(bitmap.getColor(px_mid, y));
    if (alpha > 0) {
      ++painted_rows;
      center_alpha = std::max(center_alpha, alpha);
    }
  }
  EXPECT_GT(center_alpha, 0u);
  EXPECT_LT(center_alpha, 80u);
  EXPECT_EQ(1, painted_rows);
}

TEST_F(SidebarActionViewsTest, NewTabRowUsesTabRowGeometryAndHoverSurface) {
  int pressed = 0;
  std::unique_ptr<views::View> row = CreateSidebarNewTabRow(
      base::BindRepeating([](int* count, const ui::Event&) { ++*count; },
                          &pressed),
      u"Neuer Tab");
  auto* button = views::AsViewClass<views::LabelButton>(row.get());
  ASSERT_TRUE(button);
  EXPECT_EQ(u"Neuer Tab", button->GetText());
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            row->GetPreferredSize().height());
  EXPECT_FALSE(row->GetBackground());
  button->SetState(views::Button::STATE_HOVERED);
  EXPECT_TRUE(row->GetBackground());
  button->SetState(views::Button::STATE_NORMAL);
  EXPECT_FALSE(row->GetBackground());
}

TEST_F(SidebarActionViewsTest,
       FavoritesRefreshSkipsUnchangedStateAndOnlyInvalidatesLayoutOnChange) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  tab_tree::TabTreeStore store;
  ASSERT_TRUE(store.Initialize(temp.GetPath().AppendASCII("tree.sqlite")));
  SidebarTreeViewModel model;
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  std::vector<SidebarFavoritesView::Item> items = {
      {.workspace_id = workspace,
       .node_id = base::Uuid::GenerateRandomV4(),
       .title = u"Docs",
       .active = false},
      {.workspace_id = workspace,
       .node_id = base::Uuid::GenerateRandomV4(),
       .title = u"Mail",
       .active = false},
  };
  bool can_add = true;

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 208, 120));
  auto* favorites = widget->SetContentsView(std::make_unique<SidebarFavoritesView>(
      &model, &store, base::BindLambdaForTesting([&] { return items; }),
      base::DoNothing(), base::DoNothing(), base::DoNothing(),
      base::DoNothing(), base::BindLambdaForTesting([&] { return can_add; })));
  widget->Show();
  views::test::RunScheduledLayout(widget.get());

  // First refresh after widget attachment captures the attached theme/provider.
  favorites->Refresh();
  const size_t baseline_applies = favorites->refresh_apply_count_for_testing();
  const size_t baseline_layouts =
      favorites->layout_invalidation_count_for_testing();

  // Identical items, active state, can_add and theme signature must no-op.
  favorites->Refresh();
  favorites->Refresh();
  EXPECT_EQ(baseline_applies, favorites->refresh_apply_count_for_testing());
  EXPECT_EQ(baseline_layouts,
            favorites->layout_invalidation_count_for_testing());

  // Toggling active updates button presentation without invalidating grid layout.
  items[0].active = true;
  favorites->Refresh();
  EXPECT_EQ(baseline_applies + 1u, favorites->refresh_apply_count_for_testing());
  EXPECT_EQ(baseline_layouts,
            favorites->layout_invalidation_count_for_testing());

  // Changing the Workspace accent invalidates the theme signature and refreshes.
  appearance::SetSidebarWorkspaceAccentForView(
      favorites, SkColorSetRGB(0x22, 0x88, 0xee), /*high_contrast=*/false);
  favorites->Refresh();
  EXPECT_EQ(baseline_applies + 2u, favorites->refresh_apply_count_for_testing());
  EXPECT_EQ(baseline_layouts + 1u,
            favorites->layout_invalidation_count_for_testing());

  // Adding a new favorite triggers both an apply and a layout invalidation.
  items.push_back({.workspace_id = workspace,
                   .node_id = base::Uuid::GenerateRandomV4(),
                   .title = u"Calendar",
                   .active = false});
  favorites->Refresh();
  EXPECT_EQ(baseline_applies + 3u, favorites->refresh_apply_count_for_testing());
  EXPECT_EQ(baseline_layouts + 2u,
            favorites->layout_invalidation_count_for_testing());
}

}  // namespace
}  // namespace ahoi::sidebar
