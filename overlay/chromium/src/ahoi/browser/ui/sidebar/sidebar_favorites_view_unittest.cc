// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_favorites_view.h"

#include <utility>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/scoped_feature_list.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/vector_icons/vector_icons.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/ui_base_features.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/compositor.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

TEST(SidebarFavoritesTest, ReferencesStayOrderedAndProfileSpaceLocal) {
  sync_preferences::TestingPrefServiceSyncable first;
  sync_preferences::TestingPrefServiceSyncable second;
  appearance::RegisterProfilePrefs(first.registry());
  appearance::RegisterProfilePrefs(second.registry());
  const auto space_a = base::Uuid::GenerateRandomV4();
  const auto space_b = base::Uuid::GenerateRandomV4();
  const auto page_a = base::Uuid::GenerateRandomV4();
  const auto page_b = base::Uuid::GenerateRandomV4();
  ASSERT_TRUE(
      appearance::SetSidebarFavorites(first, space_a, {page_b, page_a}));
  ASSERT_TRUE(appearance::SetSidebarFavorites(first, space_b, {page_a}));
  EXPECT_EQ((std::vector<base::Uuid>{page_b, page_a}),
            appearance::GetSidebarFavorites(first, space_a));
  EXPECT_TRUE(appearance::GetSidebarFavorites(second, space_a).empty());
  ASSERT_TRUE(appearance::SetSidebarFavorites(first, space_a, {page_b}));
  EXPECT_EQ((std::vector<base::Uuid>{page_a}),
            appearance::GetSidebarFavorites(first, space_b));
  EXPECT_FALSE(
      appearance::SetSidebarFavorites(first, space_a, {page_b, page_b}));
  EXPECT_FALSE(appearance::SetSidebarFavorites(first, space_a, {base::Uuid()}));
  EXPECT_EQ((std::vector<base::Uuid>{page_b}),
            appearance::GetSidebarFavorites(first, space_a));
  first.SetManagedPref(appearance::kSidebarFavoritesPref,
                       base::Value(base::DictValue()));
  EXPECT_FALSE(appearance::SetSidebarFavorites(first, space_a, {page_a}));
}

TEST(SidebarFavoritesTest,
     SectionVisibilityIsIndependentAndPreservesReferences) {
  sync_preferences::TestingPrefServiceSyncable first;
  sync_preferences::TestingPrefServiceSyncable second;
  appearance::RegisterProfilePrefs(first.registry());
  appearance::RegisterProfilePrefs(second.registry());
  const auto space = base::Uuid::GenerateRandomV4();
  const auto saved = base::Uuid::GenerateRandomV4();
  ASSERT_TRUE(appearance::SetSidebarFavorites(first, space, {saved}));
  EXPECT_TRUE(appearance::IsSidebarFavoritesVisible(first));
  EXPECT_TRUE(appearance::IsSidebarBookmarkShelfVisible(first));
  EXPECT_TRUE(appearance::CanToggleSidebarFavorites(first));
  first.SetBoolean(appearance::kSidebarFavoritesVisiblePref, false);
  EXPECT_FALSE(appearance::IsSidebarFavoritesVisible(first));
  EXPECT_TRUE(appearance::IsSidebarBookmarkShelfVisible(first));
  EXPECT_TRUE(appearance::IsSidebarFavoritesVisible(second));
  first.SetBoolean(appearance::kSidebarBookmarkShelfVisiblePref, false);
  EXPECT_FALSE(appearance::IsSidebarBookmarkShelfVisible(first));
  first.SetBoolean(appearance::kSidebarFavoritesVisiblePref, true);
  EXPECT_TRUE(appearance::IsSidebarFavoritesVisible(first));
  EXPECT_FALSE(appearance::IsSidebarBookmarkShelfVisible(first));
  EXPECT_EQ(std::vector<base::Uuid>{saved},
            appearance::GetSidebarFavorites(first, space));
  first.SetManagedPref(appearance::kSidebarFavoritesVisiblePref,
                       base::Value(false));
  EXPECT_FALSE(appearance::IsSidebarFavoritesVisible(first));
  EXPECT_FALSE(appearance::CanToggleSidebarFavorites(first));
}

TEST(SidebarFavoritesTest, MovedDeletedTemporaryAndFolderIdsCannotBeTargets) {
  const auto workspace = base::Uuid::GenerateRandomV4();
  tab_tree::TreeNode node{.id = base::Uuid::GenerateRandomV4(),
                          .workspace_id = workspace,
                          .type = tab_tree::TreeNodeType::kSavedPage};
  ASSERT_TRUE(IsSidebarFavoriteTarget(node, workspace));
  EXPECT_FALSE(IsSidebarFavoriteTarget(node, base::Uuid::GenerateRandomV4()));
  node.tombstone = true;
  EXPECT_FALSE(IsSidebarFavoriteTarget(node, workspace));
  node.tombstone = false;
  node.is_temporary = true;
  EXPECT_FALSE(IsSidebarFavoriteTarget(node, workspace));
  node.is_temporary = false;
  node.type = tab_tree::TreeNodeType::kFolder;
  EXPECT_FALSE(IsSidebarFavoriteTarget(node, workspace));
}

class SidebarFavoritesViewTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    compositor_features_.InitAndEnableFeature(
        ::features::kUiCompositorScrollWithLayers);
    views::ViewsTestBase::SetUp();
    ASSERT_TRUE(temp_.CreateUniqueTempDir());
    ASSERT_TRUE(store_.Initialize(temp_.GetPath().AppendASCII("tree.sqlite")));
    workspace_ = base::Uuid::GenerateRandomV4();
    for (int i = 0; i < 20; ++i) {
      items_.push_back({.workspace_id = workspace_,
                        .node_id = base::Uuid::GenerateRandomV4(),
                        .title = u"Favorite"});
    }
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    widget_->SetBounds(gfx::Rect(100, 100, 208, 150));
    favorites_ =
        widget_->SetContentsView(std::make_unique<SidebarFavoritesView>(
            &model_, &store_,
            base::BindLambdaForTesting([&] { return items_; }),
            base::BindLambdaForTesting([&](base::Uuid space, base::Uuid id) {
              EXPECT_EQ(workspace_, space);
              activated_.push_back(id);
            }),
            base::BindLambdaForTesting([&](base::Uuid space, base::Uuid id) {
              EXPECT_EQ(workspace_, space);
              closed_.push_back(id);
              if (destroy_on_close_) {
                favorites_ = nullptr;
                widget_.reset();
              }
            }),
            base::BindLambdaForTesting([&](base::Uuid space, base::Uuid id,
                                           const gfx::Point&,
                                           ui::mojom::MenuSourceType) {
              EXPECT_EQ(workspace_, space);
              menu_id_ = id;
              if (destroy_on_menu_) {
                favorites_ = nullptr;
                widget_.reset();
              }
            }),
            base::BindLambdaForTesting([&] { ++added_; }),
            base::BindLambdaForTesting([&] { return can_add_; })));
    widget_->Show();
    RunLayoutAndWaitForFrame();
  }
  void TearDown() override {
    favorites_ = nullptr;
    widget_.reset();
    views::ViewsTestBase::TearDown();
  }

  void RunLayoutAndWaitForFrame() {
    views::test::RunScheduledLayout(widget_.get());
    base::RunLoop frame;
    widget_->GetCompositor()->RequestSuccessfulPresentationTimeForNextFrame(
        base::BindOnce(
            [](base::OnceClosure quit, const viz::FrameTimingDetails&) {
              std::move(quit).Run();
            },
            frame.QuitClosure()));
    widget_->GetContentsView()->SchedulePaint();
    frame.Run();
  }

  base::test::ScopedFeatureList compositor_features_;
  base::ScopedTempDir temp_;
  tab_tree::TabTreeStore store_;
  SidebarTreeViewModel model_;
  base::Uuid workspace_;
  std::vector<SidebarFavoritesView::Item> items_;
  std::vector<base::Uuid> activated_;
  std::vector<base::Uuid> closed_;
  std::optional<base::Uuid> menu_id_;
  int added_ = 0;
  bool can_add_ = true;
  bool destroy_on_menu_ = false;
  bool destroy_on_close_ = false;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<SidebarFavoritesView> favorites_ = nullptr;
};

TEST_F(SidebarFavoritesViewTest,
       NestedOverflowScrollingCannotStartWorkspaceSwipe) {
  auto favorites = favorites_->parent()->RemoveChildViewT(favorites_.get());
  auto* host = widget_->SetContentsView(std::make_unique<views::View>());
  auto* section = host->AddChildView(std::make_unique<views::View>());
  section->SetBounds(0, 0, 208, 60);
  section->AddChildView(std::move(favorites));
  favorites_->SetBounds(0, 20, 208, 36);
  views::test::RunScheduledLayout(widget_.get());

  const gfx::Point tile =
      favorites_->item_at_for_testing(0)->GetBoundsInScreen().CenterPoint();
  EXPECT_FALSE(CanStartBrowserWorkspaceGesture(host, tile));
  const gfx::Rect host_bounds = host->GetBoundsInScreen();
  const gfx::Point below(host_bounds.x() + 10, host_bounds.bottom() - 10);
  EXPECT_TRUE(CanStartBrowserWorkspaceGesture(host, below));
  section->SetVisible(false);
  EXPECT_TRUE(CanStartBrowserWorkspaceGesture(host, tile));
}

TEST_F(SidebarFavoritesViewTest, SquaresFallbackAXAndKeyboardActivation) {
  auto* button = views::AsViewClass<views::ImageButton>(
      favorites_->item_at_for_testing(0));
  ASSERT_TRUE(button);
  EXPECT_EQ(gfx::Size(36, 36), button->GetPreferredSize());
  EXPECT_GT(favorites_->GetHeightForWidth(208), 36);
  EXPECT_FALSE(CanStartBrowserWorkspaceGesture(
      favorites_->parent(), favorites_->GetBoundsInScreen().CenterPoint()));
  EXPECT_FALSE(button->GetImage(views::Button::STATE_NORMAL).isNull());
  EXPECT_EQ(gfx::Size(16, 16),
            button->GetImage(views::Button::STATE_NORMAL).size());
  ui::AXNodeData ax;
  button->GetViewAccessibility().GetAccessibleNodeData(&ax);
  EXPECT_EQ(ax::mojom::Role::kButton, ax.role);
  EXPECT_EQ(u"Favorite",
            ax.GetString16Attribute(ax::mojom::StringAttribute::kName));
  button->RequestFocus();
  EXPECT_EQ(button, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(button->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_EQ(1u, activated_.size());
  EXPECT_EQ(items_[0].node_id, activated_.back());
  EXPECT_TRUE(button->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_SPACE, ui::EF_NONE)));
  button->OnKeyReleased(
      ui::KeyEvent(ui::EventType::kKeyReleased, ui::VKEY_SPACE, ui::EF_NONE));
  EXPECT_EQ(2u, activated_.size());
  favorites_->ShowContextMenuForView(button, gfx::Point(),
                                     ui::mojom::MenuSourceType::kKeyboard);
  EXPECT_EQ(items_[0].node_id, menu_id_);
}

TEST_F(SidebarFavoritesViewTest,
       ActiveRepeatRevealsCloseAndNextExplicitActivationClosesOnlyThatID) {
  items_[0].active = true;
  favorites_->Refresh();
  auto* button = favorites_->item_at_for_testing(0);
  button->RequestFocus();
  const ui::KeyEvent enter(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                           ui::EF_NONE);
  ui::AXNodeData before;
  button->GetViewAccessibility().GetAccessibleNodeData(&before);
  EXPECT_FALSE(before.GetString16Attribute(
                         ax::mojom::StringAttribute::kDescription).empty());
  EXPECT_TRUE(button->OnKeyPressed(enter));
  EXPECT_TRUE(activated_.empty());
  EXPECT_TRUE(closed_.empty());
  EXPECT_TRUE(button->OnKeyPressed(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_IS_REPEAT)));
  EXPECT_TRUE(closed_.empty());
  ui::AXNodeData armed;
  button->GetViewAccessibility().GetAccessibleNodeData(&armed);
  EXPECT_NE(before.GetString16Attribute(ax::mojom::StringAttribute::kName),
            armed.GetString16Attribute(ax::mojom::StringAttribute::kName));
  // A presentation refresh must not lose the explicit close affordance.
  favorites_->Refresh();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  ASSERT_EQ(1u, closed_.size());
  EXPECT_EQ(items_[0].node_id, closed_.front());
  EXPECT_EQ(20u, items_.size());
  EXPECT_TRUE(activated_.empty());

  // If native close is cancelled, it stays active with close intent consumed.
  EXPECT_TRUE(button->OnKeyPressed(enter));
  EXPECT_EQ(1u, closed_.size());
  EXPECT_TRUE(button->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE)));
  items_[0].active = false;
  favorites_->Refresh();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  ASSERT_EQ(1u, activated_.size());
  EXPECT_EQ(items_[0].node_id, activated_.front());
  EXPECT_EQ(1u, closed_.size());
}

TEST_F(SidebarFavoritesViewTest, DoubleClickOnActiveTileNeverCloses) {
  items_[0].active = true;
  favorites_->Refresh();
  auto* button = favorites_->item_at_for_testing(0);
  const gfx::Point center = button->GetLocalBounds().CenterPoint();
  const auto click = [&](int flags) {
    flags |= ui::EF_LEFT_MOUSE_BUTTON;
    button->OnMousePressed(ui::MouseEvent(
        ui::EventType::kMousePressed, center, center, ui::EventTimeForNow(),
        flags, ui::EF_LEFT_MOUSE_BUTTON));
    button->OnMouseReleased(ui::MouseEvent(
        ui::EventType::kMouseReleased, center, center, ui::EventTimeForNow(),
        flags, ui::EF_LEFT_MOUSE_BUTTON));
  };
  click(ui::EF_NONE);
  click(ui::EF_IS_DOUBLE_CLICK);
  click(ui::EF_IS_TRIPLE_CLICK);
  EXPECT_TRUE(closed_.empty());
  EXPECT_TRUE(activated_.empty());
  // A later deliberate click still closes exactly this tile.
  click(ui::EF_NONE);
  ASSERT_EQ(1u, closed_.size());
  EXPECT_EQ(items_[0].node_id, closed_.front());
}

TEST_F(SidebarFavoritesViewTest, FocusAndNativeSelectionChangesDisarmClose) {
  items_[0].active = true;
  favorites_->Refresh();
  auto* button = favorites_->item_at_for_testing(0);
  const ui::KeyEvent enter(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                           ui::EF_NONE);
  button->RequestFocus();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  favorites_->add_button_for_testing()->RequestFocus();
  button->RequestFocus();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  EXPECT_TRUE(closed_.empty());
  favorites_->DisarmCloseAffordances();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  EXPECT_TRUE(closed_.empty());
  items_[0].active = false;
  favorites_->Refresh();
  EXPECT_TRUE(button->OnKeyPressed(enter));
  EXPECT_EQ(1u, activated_.size());
  EXPECT_TRUE(closed_.empty());
}

TEST_F(SidebarFavoritesViewTest, ExplicitCloseMayDestroyItsButton) {
  items_[0].active = true;
  favorites_->Refresh();
  auto* button = favorites_->item_at_for_testing(0);
  button->RequestFocus();
  const ui::KeyEvent enter(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                           ui::EF_NONE);
  EXPECT_TRUE(button->OnKeyPressed(enter));
  destroy_on_close_ = true;
  EXPECT_TRUE(button->OnKeyPressed(enter));
  ASSERT_EQ(1u, closed_.size());
  EXPECT_EQ(items_[0].node_id, closed_.front());
  EXPECT_FALSE(widget_);
}

TEST_F(SidebarFavoritesViewTest, PlusUsesNeutralRoundedInkAndVisibleFocusToken) {
  auto* add = favorites_->add_button_for_testing();
  EXPECT_EQ(add->GetColorProvider()->GetColor(visual_style::kMutedText),
            views::InkDrop::Get(add)->GetBaseColor());
  const auto round_rect =
      views::HighlightPathGenerator::GetRoundRectForView(add);
  ASSERT_TRUE(round_rect);
  // The add tile follows the design's 10 dp tile radius (issue #50), so its
  // focus ring traces the dashed outline.
  EXPECT_EQ(10.0f, round_rect->GetSimpleRadius());
  EXPECT_EQ(visual_style::kFocusRing,
            views::FocusRing::Get(add)->GetColorId());
  add->RequestFocus();
  EXPECT_EQ(add, widget_->GetFocusManager()->GetFocusedView());
}

TEST_F(SidebarFavoritesViewTest, RevealFocusesOnlyDrawnExactWorkspaceTile) {
  const auto id = items_.back().node_id;
  EXPECT_FALSE(favorites_->FocusItem(base::Uuid::GenerateRandomV4(), id));
  EXPECT_TRUE(favorites_->FocusItem(workspace_, id));
  RunLayoutAndWaitForFrame();
  EXPECT_EQ(favorites_->item_at_for_testing(items_.size() - 1),
            widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(favorites_->GetBoundsInScreen().Contains(
      widget_->GetFocusManager()->GetFocusedView()->GetBoundsInScreen()));
  favorites_->SetVisible(false);
  EXPECT_FALSE(favorites_->FocusItem(workspace_, id));
}

TEST_F(SidebarFavoritesViewTest,
       FocusedKeyboardAndAccessibilityUseExistingContextMenu) {
  auto* button = favorites_->item_at_for_testing(0);
  button->RequestFocus();
  ASSERT_EQ(button, widget_->GetFocusManager()->GetFocusedView());
  ui::KeyEvent key(ui::EventType::kKeyPressed, ui::VKEY_F10, ui::EF_SHIFT_DOWN);
  EXPECT_TRUE(widget_->GetFocusManager()->OnKeyEvent(key));
  EXPECT_TRUE(widget_->GetFocusManager()->GetFocusedView()->OnKeyPressed(key));
  EXPECT_EQ(items_[0].node_id, menu_id_);
  EXPECT_EQ(button, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(activated_.empty());

  menu_id_.reset();
  ui::AXActionData action;
  action.action = ax::mojom::Action::kShowContextMenu;
  EXPECT_TRUE(button->HandleAccessibleAction(action));
  EXPECT_EQ(items_[0].node_id, menu_id_);
  EXPECT_EQ(button, widget_->GetFocusManager()->GetFocusedView());

  menu_id_.reset();
  EXPECT_FALSE(button->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_F10,
                   ui::EF_SHIFT_DOWN | ui::EF_COMMAND_DOWN)));
  EXPECT_FALSE(favorites_->add_button_for_testing()->OnKeyPressed(key));
  EXPECT_FALSE(menu_id_);
}

TEST_F(SidebarFavoritesViewTest, KeyboardContextMenuMayDestroyItsButton) {
  auto* button = favorites_->item_at_for_testing(0);
  button->RequestFocus();
  destroy_on_menu_ = true;
  EXPECT_TRUE(button->OnKeyPressed(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_F10, ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(items_[0].node_id, menu_id_);
  EXPECT_FALSE(widget_);
}

TEST_F(SidebarFavoritesViewTest,
       SparseTilesKeepAddAdjacentAndGridWrapsWithoutHorizontalScroll) {
  items_.resize(2);
  favorites_->Refresh();
  RunLayoutAndWaitForFrame();
  auto* last_sparse = favorites_->item_at_for_testing(1);
  auto* add = favorites_->add_button_for_testing();
  EXPECT_EQ(last_sparse->GetBoundsInScreen().right() +
                visual_style::kBookmarkShelfSpacing,
            add->GetBoundsInScreen().x());
  EXPECT_EQ(gfx::Size(42, 42), add->size());
  EXPECT_EQ(42, favorites_->GetPreferredSize(views::SizeBounds(208, 600)).height());

  for (int i = 0; i < 20; ++i) {
    items_.push_back({.workspace_id = workspace_,
                      .node_id = base::Uuid::GenerateRandomV4(),
                      .title = u"Favorite"});
  }
  favorites_->Refresh();
  RunLayoutAndWaitForFrame();
  auto* scroll =
      views::AsViewClass<views::ScrollView>(favorites_->children().front());
  ASSERT_TRUE(scroll);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kDisabled,
            scroll->GetHorizontalScrollBarMode());
  for (int width : {184, 396}) {
    SCOPED_TRACE(width);
    widget_->SetSize(gfx::Size(width, 150));
    RunLayoutAndWaitForFrame();
    auto* first = favorites_->item_at_for_testing(0);
    auto* last = favorites_->item_at_for_testing(items_.size() - 1);
    EXPECT_GE(add->parent()->height(), add->bounds().bottom());
    EXPECT_GT(last->y(), first->y());
    EXPECT_EQ(first->y(), favorites_->item_at_for_testing(4)->y());
    if (width == 184) {
      EXPECT_GT(favorites_->item_at_for_testing(5)->y(), first->y());
    } else {
      // Six per row at most, however wide the sidebar becomes.
      EXPECT_EQ(first->y(), favorites_->item_at_for_testing(5)->y());
      EXPECT_GT(favorites_->item_at_for_testing(6)->y(), first->y());
    }
    for (views::View* child : add->parent()->children()) {
      EXPECT_EQ(child->width(), child->height());
      EXPECT_GE(child->width(), 32);
      EXPECT_LE(child->width(), 42);
      EXPECT_GE(child->x(), 0);
      EXPECT_LE(child->bounds().right(), width);
    }
    last->RequestFocus();
    widget_->GetFocusManager()->AdvanceFocus(false);
    RunLayoutAndWaitForFrame();
    EXPECT_EQ(add, widget_->GetFocusManager()->GetFocusedView());
    EXPECT_TRUE(
        favorites_->GetBoundsInScreen().Contains(add->GetBoundsInScreen()));
  }
}

TEST_F(SidebarFavoritesViewTest,
       RefreshKeepsFocusedAddVisibleWhenItMovesToAnotherRow) {
  auto* scroll =
      views::AsViewClass<views::ScrollView>(favorites_->children().front());
  ASSERT_TRUE(scroll);
  ASSERT_TRUE(scroll->contents()->layer());
  for (int width : {212, 184}) {
    SCOPED_TRACE(width);
    // Fill the third row up to its last column (six at 212, five at 184).
    items_.resize(width == 212 ? 17 : 14);
    widget_->SetSize(gfx::Size(width, 134));
    favorites_->Refresh();
    RunLayoutAndWaitForFrame();
    auto* add = favorites_->add_button_for_testing();
    add->RequestFocus();
    ASSERT_EQ(add, widget_->GetFocusManager()->GetFocusedView());
    ASSERT_TRUE(
        favorites_->GetBoundsInScreen().Contains(add->GetBoundsInScreen()));
    const int previous_row_y = add->y();

    items_.push_back({.workspace_id = workspace_,
                      .node_id = base::Uuid::GenerateRandomV4(),
                      .title = u"New favorite"});
    favorites_->Refresh();
    RunLayoutAndWaitForFrame();

    EXPECT_EQ(add, favorites_->add_button_for_testing());
    EXPECT_EQ(add, widget_->GetFocusManager()->GetFocusedView());
    EXPECT_GT(add->y(), previous_row_y);
    EXPECT_GT(add->bounds().bottom(), favorites_->height());
    EXPECT_TRUE(
        favorites_->GetBoundsInScreen().Contains(add->GetBoundsInScreen()));
  }
}

TEST_F(SidebarFavoritesViewTest,
       FooterSplitHalvesSitSideBySideInTheOrdinaryRow) {
  favorites_ = nullptr;
  auto* footer = widget_->SetContentsView(std::make_unique<views::View>());
  auto* layout = footer->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      visual_style::kSidebarFooterSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  auto callback = base::BindLambdaForTesting([](const ui::Event&) {});
  auto* split = footer->AddChildView(CreateSidebarSplitActionCell(
      callback, vector_icons::kAddWeight500CustomIcon, u"New tab", callback,
      vector_icons::kGlobeIcon, u"Private window"));
  std::vector<views::View*> ordinary;
  for (int i = 0; i < 3; ++i) {
    ordinary.push_back(footer->AddChildView(CreateSidebarActionButton(
        callback, vector_icons::kGlobeIcon, u"Action")));
  }
  views::test::RunScheduledLayout(widget_.get());
  ASSERT_EQ(2u, split->children().size());
  const views::View* leading = split->children()[0];
  const views::View* trailing = split->children()[1];
  EXPECT_EQ(leading->y(), trailing->y());
  EXPECT_EQ(split->height(), leading->height());
  EXPECT_EQ(split->height(), trailing->height());
  EXPECT_EQ(leading->width(), trailing->width());
  EXPECT_EQ(visual_style::kSidebarSplitActionGap,
            trailing->x() - leading->bounds().right());
  EXPECT_EQ(visual_style::kSidebarActionCellHeight, split->height());
  for (auto* action : ordinary) {
    EXPECT_EQ(split->y(), action->y());
    EXPECT_EQ(split->bounds().bottom(), action->bounds().bottom());
    EXPECT_EQ(split->children()[0]->GetFocusBehavior(),
              action->GetFocusBehavior());
    EXPECT_EQ(split->children()[1]->GetFocusBehavior(),
              action->GetFocusBehavior());
  }
}

TEST_F(SidebarFavoritesViewTest,
       ReorderPreservesFocusRemovalKeepsConfigurationReachable) {
  auto* last = favorites_->item_at_for_testing(19);
  last->RequestFocus();
  std::swap(items_.front(), items_.back());
  favorites_->Refresh();
  RunLayoutAndWaitForFrame();
  EXPECT_EQ(last, favorites_->item_at_for_testing(0));
  EXPECT_EQ(last, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_TRUE(
      favorites_->GetBoundsInScreen().Contains(last->GetBoundsInScreen()));
  widget_->GetFocusManager()->AdvanceFocus(false);
  widget_->GetFocusManager()->AdvanceFocus(true);
  EXPECT_EQ(last, widget_->GetFocusManager()->GetFocusedView());
  items_.erase(items_.begin());
  favorites_->Refresh();
  EXPECT_EQ(favorites_->add_button_for_testing(),
            widget_->GetFocusManager()->GetFocusedView());
  can_add_ = false;
  favorites_->Refresh();
  EXPECT_FALSE(favorites_->add_button_for_testing()->GetEnabled());
}

TEST_F(SidebarFavoritesViewTest, RemovalWithDisabledAddKeepsAnotherFocusTarget) {
  auto* first = favorites_->item_at_for_testing(0);
  first->RequestFocus();
  can_add_ = false;
  items_.erase(items_.begin());
  favorites_->Refresh();
  EXPECT_FALSE(favorites_->add_button_for_testing()->GetEnabled());
  EXPECT_NE(nullptr, widget_->GetFocusManager()->GetFocusedView());
  EXPECT_EQ(favorites_->item_at_for_testing(0),
            widget_->GetFocusManager()->GetFocusedView());
}

TEST_F(SidebarFavoritesViewTest, AddTileRestsWithoutSurfaceUntilHovered) {
  auto* add = views::AsViewClass<views::Button>(
      favorites_->add_button_for_testing());
  ASSERT_TRUE(add);
  EXPECT_FALSE(add->GetBackground());
  EXPECT_TRUE(favorites_->item_at_for_testing(0)->GetBackground());
  add->SetState(views::Button::STATE_HOVERED);
  EXPECT_TRUE(add->GetBackground());
  add->SetState(views::Button::STATE_NORMAL);
  EXPECT_FALSE(add->GetBackground());
}

// Issue #50: the add tile always shows the design's dashed outline, with and
// without favorites. Hover, focus and press only add a tint under the outline.
TEST_F(SidebarFavoritesViewTest, AddTileKeepsDashedOutlineInEveryState) {
  auto* add = favorites_->add_button_for_testing();
  ASSERT_TRUE(add);
  // Counts painted and unpainted pixels on the straight part of the top edge.
  auto top_edge = [add] {
    gfx::Canvas canvas(add->size(), 1.0f, /*is_opaque=*/false);
    add->GetBorder()->Paint(*add, &canvas);
    const SkBitmap bitmap = canvas.GetBitmap();
    std::pair<int, int> counts;
    for (int x = 12; x < add->width() - 12; ++x) {
      ++(SkColorGetA(bitmap.getColor(x, 0)) ? counts.first : counts.second);
    }
    return counts;
  };
  auto expect_dashed = [&](const char* state) {
    SCOPED_TRACE(state);
    ASSERT_TRUE(add->GetBorder());
    EXPECT_EQ(gfx::Insets(8), add->GetBorder()->GetInsets());
    const auto [painted, gaps] = top_edge();
    EXPECT_GT(painted, 0);
    EXPECT_GT(gaps, 0);
  };

  ASSERT_GT(add->width(), 30);
  expect_dashed("resting with favorites");
  EXPECT_FALSE(add->GetBackground());
  EXPECT_EQ(views::InkDropHost::InkDropMode::OFF,
            views::InkDrop::Get(add)->GetMode());
  add->SetState(views::Button::STATE_HOVERED);
  expect_dashed("hovered");
  EXPECT_TRUE(add->GetBackground());
  add->SetState(views::Button::STATE_PRESSED);
  expect_dashed("pressed");
  EXPECT_TRUE(add->GetBackground());
  add->SetState(views::Button::STATE_NORMAL);
  add->RequestFocus();
  expect_dashed("focused");
  EXPECT_TRUE(add->GetBackground());
  widget_->GetFocusManager()->ClearFocus();
  EXPECT_FALSE(add->GetBackground());

  items_.clear();
  favorites_->Refresh();
  RunLayoutAndWaitForFrame();
  expect_dashed("resting without favorites");
  EXPECT_FALSE(add->GetBackground());

  can_add_ = false;
  favorites_->Refresh();
  expect_dashed("disabled");
  EXPECT_FALSE(views::AsViewClass<views::ImageButton>(add)
                   ->GetImage(views::Button::STATE_DISABLED)
                   .isNull());
}

}  // namespace
}  // namespace ahoi::sidebar
