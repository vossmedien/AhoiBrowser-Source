// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_overlay_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/test/icu_test_util.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/scrollbar/base_scroll_bar_thumb.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

constexpr int kClassicScrollBarThickness = 15;
constexpr int kOverlayScrollBarThickness = 12;

class TestScrollBarThumb final : public views::BaseScrollBarThumb {
  METADATA_HEADER(TestScrollBarThumb, views::BaseScrollBarThumb)

 public:
  explicit TestScrollBarThumb(views::ScrollBar* scroll_bar)
      : views::BaseScrollBarThumb(scroll_bar) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& /*available_size*/) const override {
    return gfx::Size(1, 1);
  }
  void OnPaint(gfx::Canvas* /*canvas*/) override {}
};

BEGIN_METADATA(TestScrollBarThumb)
END_METADATA

class TestScrollBar final : public views::ScrollBar {
  METADATA_HEADER(TestScrollBar, views::ScrollBar)

 public:
  TestScrollBar(Orientation orientation, bool overlaps_content, int thickness)
      : views::ScrollBar(orientation),
        overlaps_content_(overlaps_content),
        thickness_(thickness) {
    SetThumb(new TestScrollBarThumb(this));
  }

  int GetThickness() const override { return thickness_; }
  bool OverlapsContent() const override { return overlaps_content_; }
  gfx::Rect GetTrackBounds() const override {
    gfx::Rect bounds = GetLocalBounds();
    bounds.set_width(GetThickness());
    return bounds;
  }

 private:
  const bool overlaps_content_;
  const int thickness_;
};

BEGIN_METADATA(TestScrollBar)
END_METADATA

class WidthRecordingView final : public views::View {
  METADATA_HEADER(WidthRecordingView, views::View)

 public:
  void Layout(PassKey) override {
    recorded_widths_.push_back(width());
    recorded_visible_widths_.push_back(GetVisibleBounds().width());
  }

  void ClearRecordedWidths() {
    recorded_widths_.clear();
    recorded_visible_widths_.clear();
  }

  const std::vector<int>& recorded_widths() const { return recorded_widths_; }
  const std::vector<int>& recorded_visible_widths() const {
    return recorded_visible_widths_;
  }

 private:
  std::vector<int> recorded_widths_;
  std::vector<int> recorded_visible_widths_;
};

BEGIN_METADATA(WidthRecordingView)
END_METADATA

struct SidebarSurfaceFixture {
  std::unique_ptr<views::Widget> widget;
  raw_ptr<views::View> host = nullptr;
  raw_ptr<views::View> header = nullptr;
  raw_ptr<views::ScrollView> scroll = nullptr;
  raw_ptr<views::View> tabs_surface = nullptr;
  raw_ptr<views::View> divider = nullptr;
  raw_ptr<views::View> new_tab_row = nullptr;
  raw_ptr<views::View> open_tabs_container = nullptr;
  raw_ptr<views::View> tab_row = nullptr;
  raw_ptr<views::View> spacer = nullptr;
};

class SidebarTabsSurfaceViewTest : public views::ViewsTestBase {
 protected:
  SidebarSurfaceFixture BuildSidebarFixture(bool overlay_scrollbar,
                                            int sidebar_width,
                                            int sidebar_height,
                                            int extra_content_height = 0,
                                            bool use_system_bar = false) {
    SidebarSurfaceFixture f;
    f.widget =
        CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    f.widget->SetBounds(gfx::Rect(0, 0, sidebar_width, sidebar_height));

    auto host = std::make_unique<views::View>();
    auto* host_layout =
        host->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical,
            gfx::Insets::TLBR(visual_style::kSidebarTopInset,
                              visual_style::kSidebarHorizontalInset,
                              visual_style::kSidebarBottomInset,
                              visual_style::kSidebarHorizontalInset),
            visual_style::kSidebarSectionSpacing));
    host_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto header = std::make_unique<views::View>();
    header->SetPreferredSize(gfx::Size(0, visual_style::kSidebarActionCellHeight));
    f.header = host->AddChildView(std::move(header));

    auto tabs_surface = CreateSidebarTabsSurfaceView();
    auto* surface_layout =
        tabs_surface->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical));
    surface_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    f.divider = tabs_surface->AddChildView(CreateSidebarSectionDivider(
        base::BindRepeating([](const ui::Event&) {}), u"Alle schließen"));
    f.new_tab_row = tabs_surface->AddChildView(
        CreateSidebarNewTabRow(base::BindRepeating([](const ui::Event&) {}),
                               u"Neuer Tab"));

    auto open_tabs = CreateOpenTabsDropTargetView(base::BindRepeating(
        [](const base::Uuid&) { return false; }));
    RemoteTabRowModel remote_model;
    remote_model.tab.id = base::Uuid::GenerateRandomV4();
    remote_model.tab.device_id = base::Uuid::GenerateRandomV4();
    remote_model.tab.url = "https://example.test/chatgpt";
    remote_model.tab.title = "ChatGPT";
    f.tab_row = open_tabs->AddChildView(
        CreateRemoteTabRowView(std::move(remote_model), {}));
    f.spacer = open_tabs->AddChildView(std::make_unique<views::View>());
    f.spacer->SetPreferredSize(gfx::Size(0, extra_content_height));
    f.open_tabs_container = tabs_surface->AddChildView(std::move(open_tabs));
    surface_layout->SetFlexForView(f.open_tabs_container, 1,
                                   /*use_min_size=*/true);
    f.tabs_surface = tabs_surface.get();

    auto scroll = std::make_unique<views::ScrollView>(
        views::ScrollView::ScrollWithLayers::kEnabled);
    scroll->SetBackgroundColor(std::nullopt);
    scroll->SetDrawOverflowIndicator(false);
    scroll->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll->SetUseContentsPreferredSize(true);
    scroll->SetVerticalScrollBar(std::make_unique<TestScrollBar>(
        views::ScrollBar::Orientation::kVertical, overlay_scrollbar,
        overlay_scrollbar ? kOverlayScrollBarThickness
                          : kClassicScrollBarThickness));
    scroll->SetContents(std::move(tabs_surface));
    views::View* flex_child = nullptr;
#if BUILDFLAG(IS_MAC)
    if (use_system_bar) {
      auto media = std::make_unique<views::View>();
      media->SetVisible(false);
      auto* inset =
          scroll->contents()->AddChildView(std::make_unique<views::View>());
      auto viewport = std::make_unique<SidebarMediaOverlayView>(
          std::move(scroll), std::move(media), inset);
      f.scroll = viewport->scroll_view();
      ConfigureSidebarTabScroll(*f.scroll, *viewport, nullptr);
      flex_child = host->AddChildView(std::move(viewport));
    } else
#endif
    {
      f.scroll = host->AddChildView(std::move(scroll));
      flex_child = f.scroll;
    }
    host_layout->SetFlexForView(flex_child, 1, /*use_min_size=*/false);

    f.host = f.widget->SetContentsView(std::move(host));
    f.widget->Show();
    views::test::RunScheduledLayout(f.widget.get());
    return f;
  }

  void ExpectSymmetricRowMargins(const SidebarSurfaceFixture& f,
                                 const views::View* row) const {
    const gfx::Rect in_host = views::View::ConvertRectToTarget(
        row, f.host, row->GetLocalBounds());
    const int left_inset = in_host.x();
    const int right_inset = f.host->width() - in_host.right();
    EXPECT_EQ(visual_style::kSidebarHorizontalInset, left_inset);
    EXPECT_EQ(left_inset, right_inset);

    gfx::Rect pill_in_host = in_host;
    pill_in_host.Inset(
        gfx::Insets::VH(0, visual_style::kSidebarTabRowHorizontalInset));
    const int pill_left_inset = pill_in_host.x();
    const int pill_right_inset = f.host->width() - pill_in_host.right();
    EXPECT_EQ(visual_style::kSidebarHorizontalInset +
                  visual_style::kSidebarTabRowHorizontalInset,
              pill_left_inset);
    EXPECT_EQ(pill_left_inset, pill_right_inset);
  }
};

#if BUILDFLAG(IS_MAC)
TEST_F(SidebarTabsSurfaceViewTest, MacThumbUsesOnlyTheExistingSideMargin) {
  auto f = BuildSidebarFixture(false, visual_style::kSidebarWidthDefault,
                               240, 500, /*use_system_bar=*/true);
  ASSERT_TRUE(f.scroll->vertical_scroll_bar()->GetVisible());
  EXPECT_EQ(0, f.scroll->GetScrollBarLayoutWidth());
  EXPECT_EQ(f.host->width(), f.scroll->width());
  ExpectSymmetricRowMargins(f, f.new_tab_row);
  ExpectSymmetricRowMargins(f, f.tab_row);
  auto* bar = f.scroll->vertical_scroll_bar();
  f.scroll->ScrollToPosition(bar, 25);  // Reveal even auto-hiding scrollers.
  views::test::RunScheduledLayout(f.widget.get());
  const int initial = bar->GetPosition();
  ASSERT_FALSE(bar->children().empty());
  auto* thumb = bar->children().front().get();
  const auto bounds = views::View::ConvertRectToTarget(
      thumb, f.host, thumb->GetLocalBounds());
  EXPECT_LE(bounds.right(),
            f.host->width() - visual_style::kSidebarResizeAreaWidth);
  EXPECT_GE(bounds.x(), f.host->width() - visual_style::kSidebarHorizontalInset -
                            visual_style::kSidebarTabRowHorizontalInset);
  ASSERT_EQ(thumb, f.host->GetEventHandlerForPoint(bounds.CenterPoint()));
  // RootView performs hit testing and dispatch. Widget capture additionally
  // requires a physical mouse button to be held down on macOS.
  auto* root = f.widget->GetRootView();
  auto point =
      views::View::ConvertPointToTarget(f.host, root, bounds.CenterPoint());
  auto mouse = [&](ui::EventType type, int flags, int changed) {
    return ui::MouseEvent(type, point, point, base::TimeTicks::Now(), flags,
                          changed);
  };
  ASSERT_TRUE(root->OnMousePressed(mouse(ui::EventType::kMousePressed,
                                        ui::EF_LEFT_MOUSE_BUTTON,
                                        ui::EF_LEFT_MOUSE_BUTTON)));
  point.Offset(0, 25);
  EXPECT_TRUE(root->OnMouseDragged(
      mouse(ui::EventType::kMouseDragged, ui::EF_LEFT_MOUSE_BUTTON, 0)));
  root->OnMouseReleased(
      mouse(ui::EventType::kMouseReleased, ui::EF_NONE, ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_GT(bar->GetPosition(), initial);
  f.spacer->SetPreferredSize(gfx::Size());
  views::test::RunScheduledLayout(f.widget.get());
  EXPECT_FALSE(f.scroll->vertical_scroll_bar()->GetVisible());
  ExpectSymmetricRowMargins(f, f.tab_row);
}
#endif

TEST_F(SidebarTabsSurfaceViewTest,
       SymmetricMarginsWithoutScrollbarUnderClassicScrollBar) {
  SidebarSurfaceFixture f = BuildSidebarFixture(
      /*overlay_scrollbar=*/false, visual_style::kSidebarWidthDefault, 480);

  for (const int width : {visual_style::kSidebarWidthDefault,
                          visual_style::kSidebarWidthMinimum, 360}) {
    f.widget->SetBounds(gfx::Rect(0, 0, width, 480));
    views::test::RunScheduledLayout(f.widget.get());

    EXPECT_FALSE(f.scroll->vertical_scroll_bar()->GetVisible());
    EXPECT_EQ(gfx::Insets(), f.tabs_surface->GetInsets());
    EXPECT_EQ(width - 2 * visual_style::kSidebarHorizontalInset,
              f.tabs_surface->width());
    EXPECT_FALSE(f.scroll->IsHorizontalContentOverflowing());

    ExpectSymmetricRowMargins(f, f.divider);
    ExpectSymmetricRowMargins(f, f.new_tab_row);
    ExpectSymmetricRowMargins(f, f.tab_row);

    const gfx::Rect header_in_host = views::View::ConvertRectToTarget(
        f.header, f.host, f.header->GetLocalBounds());
    const gfx::Rect tab_in_host = views::View::ConvertRectToTarget(
        f.tab_row, f.host, f.tab_row->GetLocalBounds());
    EXPECT_EQ(header_in_host.x(), tab_in_host.x());
    EXPECT_EQ(header_in_host.right(), tab_in_host.right());
  }
}

TEST_F(SidebarTabsSurfaceViewTest,
       ClassicScrollbarReservesWidthOnlyWhileOverflowingAndRestoresSymmetry) {
  SidebarSurfaceFixture f = BuildSidebarFixture(
      /*overlay_scrollbar=*/false, visual_style::kSidebarWidthDefault, 240,
      /*extra_content_height=*/500);

  const int full_scroll_width =
      visual_style::kSidebarWidthDefault -
      2 * visual_style::kSidebarHorizontalInset;
  const int expected_classic_viewport_width =
      full_scroll_width - kClassicScrollBarThickness;

  ASSERT_TRUE(f.scroll->vertical_scroll_bar()->GetVisible());
  EXPECT_EQ(gfx::Insets(), f.tabs_surface->GetInsets());
  EXPECT_EQ(expected_classic_viewport_width, f.tabs_surface->width());
  EXPECT_EQ(expected_classic_viewport_width, f.tab_row->width());
  EXPECT_EQ(expected_classic_viewport_width, f.divider->width());
  EXPECT_FALSE(f.scroll->IsHorizontalContentOverflowing());

  // Divider action ("Alle schließen") stays fully inside the visible viewport
  // and is never clipped behind the classic vertical scrollbar.
  ASSERT_EQ(2u, f.divider->children().size());
  const views::View* clear_action = f.divider->children()[1];
  const gfx::Rect action_in_surface = views::View::ConvertRectToTarget(
      clear_action, f.tabs_surface, clear_action->GetLocalBounds());
  EXPECT_LE(action_in_surface.right(), f.scroll->GetVisibleRect().right());

  // Shrinking content below the viewport hides the scrollbar and restores
  // symmetric left and right margins.
  f.spacer->SetPreferredSize(gfx::Size(0, 0));
  views::test::RunScheduledLayout(f.widget.get());

  EXPECT_FALSE(f.scroll->vertical_scroll_bar()->GetVisible());
  EXPECT_EQ(full_scroll_width, f.tabs_surface->width());
  EXPECT_FALSE(f.scroll->IsHorizontalContentOverflowing());
  ExpectSymmetricRowMargins(f, f.divider);
  ExpectSymmetricRowMargins(f, f.new_tab_row);
  ExpectSymmetricRowMargins(f, f.tab_row);
}

TEST_F(SidebarTabsSurfaceViewTest,
       OverlayScrollbarKeepsSymmetricMarginsWhenOverflowing) {
  SidebarSurfaceFixture f = BuildSidebarFixture(
      /*overlay_scrollbar=*/true, visual_style::kSidebarWidthDefault, 240,
      /*extra_content_height=*/500);

  EXPECT_TRUE(f.scroll->vertical_scroll_bar()->GetVisible());
  EXPECT_EQ(0, f.scroll->GetScrollBarLayoutWidth());
  EXPECT_FALSE(f.scroll->IsHorizontalContentOverflowing());
  ExpectSymmetricRowMargins(f, f.divider);
  ExpectSymmetricRowMargins(f, f.new_tab_row);
  ExpectSymmetricRowMargins(f, f.tab_row);
}

TEST_F(SidebarTabsSurfaceViewTest,
       ClassicScrollbarHeightTicksDoNotBounceChildWidthWhenNotOverflowing) {
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  constexpr int kScrollWidth = 260;
  constexpr int kScrollHeight = 300;
  widget->SetBounds(gfx::Rect(0, 0, kScrollWidth, kScrollHeight));

  auto tabs_surface = CreateSidebarTabsSurfaceView();
  auto* surface_layout =
      tabs_surface->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  surface_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  auto* recorder =
      tabs_surface->AddChildView(std::make_unique<WidthRecordingView>());
  recorder->SetPreferredSize(gfx::Size(0, 100));

  auto scroll = std::make_unique<views::ScrollView>(
      views::ScrollView::ScrollWithLayers::kEnabled);
  scroll->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll->SetUseContentsPreferredSize(true);
  scroll->SetVerticalScrollBar(std::make_unique<TestScrollBar>(
      views::ScrollBar::Orientation::kVertical, /*overlaps_content=*/false,
      kClassicScrollBarThickness));
  scroll->SetContents(std::move(tabs_surface));

  views::ScrollView* scroll_ptr = widget->SetContentsView(std::move(scroll));
  widget->Show();
  views::test::RunScheduledLayout(widget.get());
  ASSERT_FALSE(scroll_ptr->vertical_scroll_bar()->GetVisible());
  ASSERT_EQ(kScrollWidth, recorder->width());
  recorder->ClearRecordedWidths();

  for (const int height : {120, 140, 160}) {
    recorder->SetPreferredSize(gfx::Size(0, height));
    views::test::RunScheduledLayout(widget.get());
  }

  ASSERT_FALSE(recorder->recorded_widths().empty());
  for (const int width : recorder->recorded_widths()) {
    EXPECT_EQ(kScrollWidth, width);
  }
  for (const int visible_width : recorder->recorded_visible_widths()) {
    EXPECT_EQ(kScrollWidth, visible_width);
  }
}

TEST_F(SidebarTabsSurfaceViewTest,
       StandaloneTabsSurfaceWithoutScrollViewKeepsFullSymmetricWidth) {
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, visual_style::kSidebarWidthDefault, 320));

  auto host = std::make_unique<views::View>();
  auto* host_layout =
      host->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical,
          gfx::Insets::VH(visual_style::kSidebarTopInset,
                          visual_style::kSidebarHorizontalInset)));
  host_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto body = CreateSidebarTabsSurfaceView();
  auto* body_layout =
      body->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  body_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  views::View* divider = body->AddChildView(CreateSidebarSectionDivider(
      base::BindRepeating([](const ui::Event&) {}), u"Alle schließen",
      u"Offene Tabs"));
  views::View* body_ptr = host->AddChildView(std::move(body));
  host_layout->SetFlexForView(body_ptr, 1, /*use_min_size=*/false);

  views::View* host_ptr = widget->SetContentsView(std::move(host));
  widget->Show();
  views::test::RunScheduledLayout(widget.get());

  EXPECT_EQ(gfx::Insets(), body_ptr->GetInsets());
  const gfx::Rect divider_in_host = views::View::ConvertRectToTarget(
      divider, host_ptr, divider->GetLocalBounds());
  EXPECT_EQ(visual_style::kSidebarHorizontalInset, divider_in_host.x());
  EXPECT_EQ(visual_style::kSidebarHorizontalInset,
            host_ptr->width() - divider_in_host.right());
}

TEST_F(SidebarTabsSurfaceViewTest,
       LocalOnlyRemoteRowExplainsAndDoesNotExposeTarget) {
  base::test::ScopedRestoreICUDefaultLocale locale("de");
  int opened = 0;
  int explained = 0;
  RemoteTabRowModel model;
  model.device_type = sync::DeviceType::kMacDesktop;
  model.tab.id = base::Uuid::GenerateRandomV4();
  model.tab.device_id = base::Uuid::GenerateRandomV4();
  model.tab.url = "file:///private/secret-plan.pdf";
  model.tab.title = "Secret plan";
  model.tab.local_scheme = "file";
  model.is_local_only_placeholder = true;
  RemoteTabRowActions actions;
  actions.open_here = base::BindRepeating(
      [](int* count, sync::RemoteTabRecord) { ++*count; }, &opened);
  actions.activate_local_only =
      base::BindRepeating([](int* count) { ++*count; }, &explained);

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* row = widget->SetContentsView(
      CreateRemoteTabRowView(std::move(model), std::move(actions)));
  row->SetBounds(0, 0, 240, visual_style::kSidebarTabRowHeight);
  widget->Show();
  const gfx::Point center = row->GetLocalBounds().CenterPoint();
  row->OnMousePressed(ui::MouseEvent(
      ui::EventType::kMousePressed, center, center, base::TimeTicks::Now(),
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));
  row->OnMouseReleased(ui::MouseEvent(
      ui::EventType::kMouseReleased, center, center, base::TimeTicks::Now(),
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_EQ(0, opened);
  EXPECT_EQ(1, explained);
  EXPECT_EQ(views::View::FocusBehavior::ALWAYS, row->GetFocusBehavior());

  ui::AXNodeData ax_data;
  row->GetViewAccessibility().GetAccessibleNodeData(&ax_data);
  const std::string name = ax_data.GetStringAttribute(
      ax::mojom::StringAttribute::kName);
  EXPECT_EQ("Datei auf anderem Mac", name);
  EXPECT_EQ(std::string::npos, name.find("secret-plan.pdf"));
  EXPECT_EQ(std::string::npos, name.find("Secret plan"));
}

}  // namespace
}  // namespace ahoi::sidebar
