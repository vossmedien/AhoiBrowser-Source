// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_bookmark_menu.h"
#include "ahoi/browser/ui/sidebar/sidebar_bookmark_shelf_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/javascript_dialog_manager.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/display/screen.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/menu/menu_types.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"

namespace {

using Mode = ahoi::sidebar::SidebarPresentationMode;

// Names the panel and focus state for a reveal that never settled.
std::string DescribeRevealState(BrowserView* view,
                                TabStripModel* model,
                                tabs::TabInterface* expected) {
  views::View* const focus = view->GetFocusManager()->GetFocusedView();
  tabs::TabInterface* const focused_tab =
      focus ? ahoi::sidebar::GetOpenTabForView(focus).get() : nullptr;
  return base::StringPrintf(
      "panel=%d focused=%s focused_tab=%d expected_tab=%d active_tab=%d "
      "widget_active=%d",
      view->ahoi_modal_overlay_controller()->IsShowingAnyPanel(),
      focus ? std::string(focus->GetClassName()).c_str() : "none",
      focused_tab ? model->GetIndexOfTab(focused_tab) : -1,
      expected ? model->GetIndexOfTab(expected) : -1, model->active_index(),
      view->GetWidget()->IsActive());
}

void RunFor(base::TimeDelta delay) {
  base::RunLoop run_loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitClosure(), delay);
  run_loop.Run();
}

ahoi::sidebar::SidebarBookmarkShelfView* FindShelf(views::View* view) {
  if (auto* shelf =
          views::AsViewClass<ahoi::sidebar::SidebarBookmarkShelfView>(view)) {
    return shelf;
  }
  for (views::View* child : view->children()) {
    if (auto* shelf = FindShelf(child)) {
      return shelf;
    }
  }
  return nullptr;
}

template <typename T>
T* FindDescendant(views::View* root) {
  if (auto* match = views::AsViewClass<T>(root)) {
    return match;
  }
  for (views::View* child : root->children()) {
    if (auto* match = FindDescendant<T>(child)) {
      return match;
    }
  }
  return nullptr;
}

// The header's visibility action, found by the name it carries while the
// hidden sidebar is revealed (either UI language).
views::Button* FindPinSidebarButton(views::View* root) {
  if (auto* button = views::AsViewClass<views::Button>(root)) {
    const std::u16string tooltip = button->GetTooltipText();
    if (tooltip == u"Pin sidebar" || tooltip == u"Seitenleiste anheften") {
      return button;
    }
  }
  for (views::View* child : root->children()) {
    if (views::Button* button = FindPinSidebarButton(child)) {
      return button;
    }
  }
  return nullptr;
}

views::View* FindRuntimeTabRow(views::View* root, tabs::TabInterface* tab) {
  if (ahoi::sidebar::GetOpenTabForView(root).get() == tab) {
    return root;
  }
  for (views::View* child : root->children()) {
    if (views::View* row = FindRuntimeTabRow(child, tab)) {
      return row;
    }
  }
  return nullptr;
}

}  // namespace

class AhoiSidebarEdgeRevealMenuBrowserTest
    : public VerticalTabsBrowserTestMixin<InProcessBrowserTest> {
 protected:
  VerticalTabStripRegionView* region_view() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->vertical_tab_strip_region_view_for_testing();
  }

  views::View* sidebar() { return region_view()->ahoi_sidebar_tree_view(); }

  // Hides the sidebar, reveals it at the window edge and moves the real
  // pointer and keyboard focus out of it, so only a menu may hold it open.
  void RevealWithPointerAndFocusOutside() {
    BrowserView& browser_view =
        *BrowserView::GetBrowserViewForBrowser(browser());
    ASSERT_TRUE(browser_view.IsAhoiBrowserSurface());
    VerticalTabStripRegionView* const region = region_view();
    ASSERT_TRUE(region);
    ASSERT_TRUE(sidebar());
    views::Widget* const widget = browser_view.GetWidget();
    ASSERT_TRUE(widget);

    ASSERT_TRUE(browser_view.SetAhoiSidebarPresentationMode(Mode::kHidden));
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !sidebar()->GetVisible(); }));
    region->SetAhoiSidebarEdgeRevealed(true);
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return sidebar()->GetVisible(); }));
    ASSERT_TRUE(region->IsAhoiSidebarEdgeRevealed());

    const gfx::Point cursor = display::Screen::Get()->GetCursorScreenPoint();
    if (region->GetBoundsInScreen().Contains(cursor)) {
      gfx::Rect window_bounds = widget->GetWindowBoundsInScreen();
      window_bounds.set_x(cursor.x() + 1);
      widget->SetBounds(window_bounds);
    }
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !region->IsMouseHovered(); }));
    ClearFocus();
  }

  void ClearFocus() {
    if (views::FocusManager* const focus = region_view()->GetFocusManager()) {
      focus->ClearFocus();
    }
  }

  // The pointer leaves the sidebar for the open menu, which arms the hide
  // check; the sidebar must stay through three hide delays.
  void ExpectOpenMenuHoldsSidebar() {
    VerticalTabStripRegionView* const region = region_view();
    ASSERT_TRUE(ahoi::sidebar::IsBrowserSidebarMenuRunning(sidebar()));
    region->OnMouseExited(
        ui::MouseEvent(ui::EventType::kMouseExited, gfx::Point(), gfx::Point(),
                       ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE));
    RunFor(3 * ahoi::visual_style::kSidebarEdgeRevealHideDelay);
    EXPECT_TRUE(ahoi::sidebar::IsBrowserSidebarMenuRunning(sidebar()));
    EXPECT_FALSE(region->IsMouseHovered());
    EXPECT_TRUE(region->IsAhoiSidebarEdgeRevealed());
    EXPECT_TRUE(sidebar()->GetVisible());
  }

  // Call after closing the menu. No further pointer event: the hide check
  // that the open menu kept re-arming retracts the sidebar now.
  void ExpectSidebarRetractsAfterMenu() {
    VerticalTabStripRegionView* const region = region_view();
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return !ahoi::sidebar::IsBrowserSidebarMenuRunning(sidebar());
    }));
    // A closing menu may hand focus back to its anchor inside the sidebar;
    // focus is not what this test is about.
    ClearFocus();
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return !region->IsAhoiSidebarEdgeRevealed(); }));
    EXPECT_TRUE(region->IsAhoiSidebarHidden());
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !sidebar()->GetVisible(); }));
  }
};

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       ThumbnailCacheRetainsViewportAndClearsInvalidImages) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  auto* tab = browser()->tab_strip_model()->GetActiveTab();
  auto* helper = ThumbnailTabHelper::From(tab);
  ASSERT_TRUE(helper);
  auto thumbnail = helper->thumbnail();
  ahoi::sidebar::CachedTabThumbnail cache(base::DoNothing());
  cache.Observe(tab);

  // Feed Chromium's real asynchronous thumbnail publication, not a prepared
  // paint fixture: the old subscription cropped 320x640 to 320x180 here.
  for (gfx::Size size : {gfx::Size(320, 640), gfx::Size(640, 320)}) {
    thumbnail->ClearData();
    SkBitmap bitmap;
    bitmap.allocN32Pixels(size.width(), size.height());
    bitmap.eraseColor(SK_ColorRED);
    bitmap.eraseArea(SkIRect::MakeXYWH(0, size.height() - 40, size.width(), 40),
                     SK_ColorYELLOW);
    thumbnail->AssignSkBitmap(bitmap);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return cache.image().size() == size; }));
    const SkColor bottom =
        cache.image().GetRepresentation(1.0f).GetBitmap().getColor(
            size.width() / 2, size.height() - 10);
    EXPECT_GT(SkColorGetR(bottom), 200u);
    EXPECT_GT(SkColorGetG(bottom), 200u);
    EXPECT_LT(SkColorGetB(bottom), 40u);
  }
  thumbnail->ClearData();
  EXPECT_TRUE(cache.image().isNull());
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       FirstSplitHoverRecapturesLatePreSplitImage) {
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  view->GetWidget()->SetBounds(gfx::Rect(80, 80, 1000, 800));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  auto* const model = browser()->tab_strip_model();
  model->ActivateTabAt(0);
  auto* const left = model->GetTabAtIndex(0);
  auto* const right = model->GetTabAtIndex(1);
  auto* const helper = ThumbnailTabHelper::From(left);
  ASSERT_TRUE(helper);
  ahoi::sidebar::CachedTabThumbnail decoded(base::DoNothing());
  decoded.Observe(left);
  const gfx::Size wide =
      left->GetContents()->GetRenderWidgetHostView()->GetViewBounds().size();
  model->AddToNewSplit(
      {0, 1},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    const gfx::Size pane =
        left->GetContents()->GetRenderWidgetHostView()->GetViewBounds().size();
    return !pane.IsEmpty() && pane.width() < wide.width() * 3 / 4 &&
           FindRuntimeTabRow(sidebar(), left);
  }));
  for (auto* tab : {left, right}) {
    // Wait for the renderer's split-sized frame, not merely Views layout.
    content::RenderFrameSubmissionObserver frame(tab->GetContents());
    frame.SetWaitForNextFrame();
    ASSERT_TRUE(
        content::ExecJs(tab->GetContents(),
                        "document.body.style.background = 'rgb(0, 255, 0)';"));
    frame.WaitForNextFrameSubmission();
    content::WaitForCopyableViewInWebContents(tab->GetContents());
  }
  ASSERT_NE(ThumbnailImage::CaptureReadiness::kNotReady,
            helper->thumbnail()->GetCaptureReadiness());

  // Reproduce a pre-split surface copy whose JPEG is delivered only after
  // split layout. The real host cache also receives this native publication.
  SkBitmap bitmap;
  bitmap.allocN32Pixels(wide.width(), wide.height());
  bitmap.eraseColor(SK_ColorRED);
  helper->thumbnail()->AssignSkBitmap(bitmap);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return decoded.image().size() == wide; }));
  const auto old_data = helper->thumbnail()->data();

  // Exactly one hover event through the production runtime row/host path.
  // Do not resize, publish a replacement fixture, or hover a second time.
  views::View* const row = FindRuntimeTabRow(sidebar(), left);
  ASSERT_TRUE(row);
  row->OnMouseEntered(ui::MouseEvent(
      ui::EventType::kMouseEntered, gfx::Point(4, 4), gfx::Point(4, 4),
      ui::EventTimeForNow(), ui::EF_NONE, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&]() {
    if (helper->thumbnail()->data() == old_data || decoded.image().isNull()) {
      return false;
    }
    const auto& captured = decoded.image();
    const SkBitmap& pixels = captured.GetRepresentation(1.0f).GetBitmap();
    const SkColor center =
        pixels.getColor(pixels.width() / 2, pixels.height() / 2);
    return captured.width() < wide.width() * 3 / 4 &&
           SkColorGetG(center) > 200u && SkColorGetR(center) < 40u;
  }));
  const gfx::Size pane =
      left->GetContents()->GetRenderWidgetHostView()->GetViewBounds().size();
  // Native capture removes its scrollbar strip and rounds thumbnail pixels.
  EXPECT_NEAR(
      static_cast<double>(pane.width()) / pane.height(),
      static_cast<double>(decoded.image().width()) / decoded.image().height(),
      0.08);
  EXPECT_EQ(left, model->GetActiveTab());
}

// Crest fc93f389: an edge-revealed hidden sidebar stays open while a context
// menu opened from it is showing, even with the pointer outside the sidebar
// (over the part of the menu that extends past it), and retracts on the
// first hide check after the menu has closed.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       RevealedSidebarStaysOpenUnderItsContextMenu) {
  ASSERT_NO_FATAL_FAILURE(RevealWithPointerAndFocusOutside());
  views::View* const host = sidebar();
  views::Widget* const widget = host->GetWidget();

  // The model outlives the runner the host owns; the scoped release below
  // runs first, also when an assertion ends the test early.
  ui::SimpleMenuModel model(/*delegate=*/nullptr);
  model.AddItem(1, u"Ahoi");
  auto runner =
      std::make_unique<views::MenuRunner>(&model, views::MenuRunner::NO_FLAGS);
  views::MenuRunner* const menu = runner.get();
  ahoi::sidebar::SetBrowserSidebarContextMenuRunnerForTesting(
      host, std::move(runner));
  base::ScopedClosureRunner release_menu(base::BindOnce(
      [](views::View* sidebar_host) {
        ahoi::sidebar::SetBrowserSidebarContextMenuRunnerForTesting(
            sidebar_host, nullptr);
      },
      host));
  menu->RunMenuAt(
      widget, /*button_controller=*/nullptr, host->GetBoundsInScreen(),
      views::MenuAnchorPosition::kTopLeft, ui::mojom::MenuSourceType::kMouse);
  ASSERT_TRUE(menu->IsRunning());

  ASSERT_NO_FATAL_FAILURE(ExpectOpenMenuHoldsSidebar());
  EXPECT_TRUE(menu->IsRunning());

  menu->Cancel();
  ASSERT_NO_FATAL_FAILURE(ExpectSidebarRetractsAfterMenu());
}

// The bookmark folder menu runs in its own menu window outside the sidebar
// and is owned by the bookmark shelf, not the host's context menu runner. It
// holds the edge-revealed sidebar open the same way.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       RevealedSidebarStaysOpenUnderBookmarkFolderMenu) {
  bookmarks::BookmarkModel* const model =
      BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile());
  ASSERT_TRUE(model);
  bookmarks::test::WaitForBookmarkModelToLoad(model);
  const bookmarks::BookmarkNode* const folder =
      model->AddFolder(model->bookmark_bar_node(), 0, u"Ahoi");
  model->AddURL(folder, 0, u"Docs", GURL("https://example.test/docs"));

  ASSERT_NO_FATAL_FAILURE(RevealWithPointerAndFocusOutside());
  ahoi::sidebar::SidebarBookmarkShelfView* const shelf = FindShelf(sidebar());
  ASSERT_TRUE(shelf);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return shelf->bookmark_item_count_for_testing() > 0; }));
  auto* const button =
      views::AsViewClass<views::Button>(shelf->bookmark_item_at_for_testing(0));
  ASSERT_TRUE(button);

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  ASSERT_TRUE(shelf->folder_menu_for_testing());
  ASSERT_TRUE(shelf->folder_menu_for_testing()->menu_for_testing());

  ASSERT_NO_FATAL_FAILURE(ExpectOpenMenuHoldsSidebar());
  ASSERT_TRUE(shelf->folder_menu_for_testing());

  shelf->folder_menu_for_testing()->Cancel();
  ASSERT_NO_FATAL_FAILURE(ExpectSidebarRetractsAfterMenu());
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       RevealActiveExpandsAncestorsWithoutNavigating) {
  namespace shortcuts = ahoi::shortcuts;
  using Result = ahoi::tab_tree::TabTreeStore::Result;
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  auto* const model = browser()->tab_strip_model();
  auto* const active = model->GetActiveTab();
  auto* const contents = active->GetContents();
  auto* const bridge =
      ahoi::SessionBridgeFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(bridge);
  const auto saved_id = bridge->SaveTabAtWorkspaceRoot(browser(), active);
  ASSERT_TRUE(saved_id);
  base::Uuid inner;
  base::Uuid outer;
  auto* const store = bridge->tab_tree_store();
  // The store wraps only saved pages, so the page is wrapped twice: the second
  // folder takes the page's place inside the first one.
  ASSERT_EQ(Result::kOk, store->CreateFolderAroundNode(
      *saved_id, u"Outer", base::Time::Now(), &outer));
  ASSERT_EQ(Result::kOk, store->CreateFolderAroundNode(
      *saved_id, u"Inner", base::Time::Now(), &inner));
  ahoi::tab_tree::TreeNode inner_node;
  ASSERT_EQ(Result::kOk, store->GetNode(inner, &inner_node));
  ASSERT_EQ(outer, inner_node.parent_id);
  ahoi::tab_tree::TreeNode before;
  ASSERT_EQ(Result::kOk, store->GetNode(*saved_id, &before));
  const auto workspace = bridge->GetActiveWorkspaceForWindow(browser());
  ASSERT_TRUE(content::ExecJs(contents,
      "document.body.innerHTML='<input id=draft>';"
      "document.querySelector('#draft').value='NAV-kept';"));
  ASSERT_TRUE(view->SetAhoiSidebarPresentationMode(Mode::kHidden));
  ASSERT_TRUE(base::test::RunUntil([&] { return !sidebar()->GetVisible(); }));
  auto* const tree = FindDescendant<ahoi::sidebar::SidebarTreeView>(sidebar());
  ASSERT_TRUE(tree);
  EXPECT_FALSE(tree->GetMaterializedRowForTesting(*saved_id));
  // A menu's availability query must not reveal, expand or focus anything.
  EXPECT_TRUE(view->CanExecuteAhoiShortcutCommand(shortcuts::kRevealActiveTab));
  EXPECT_FALSE(sidebar()->GetVisible());
  EXPECT_FALSE(tree->GetMaterializedRowForTesting(*saved_id));
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kRevealActiveTab));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return sidebar()->IsDrawn() && tree->HasFocus() &&
           tree->GetMaterializedRowForTesting(*saved_id);
  }));
  EXPECT_EQ(Mode::kHidden, view->GetAhoiSidebarPresentationMode());
  EXPECT_EQ(workspace, bridge->GetActiveWorkspaceForWindow(browser()));
  EXPECT_EQ(1, model->count());
  EXPECT_EQ(contents, model->GetActiveWebContents());
  EXPECT_EQ("NAV-kept", content::EvalJs(contents,
      "document.querySelector('#draft').value"));
  ahoi::tab_tree::TreeNode after;
  ASSERT_EQ(Result::kOk, store->GetNode(*saved_id, &after));
  EXPECT_EQ(before, after);
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       QueuedRevealUsesCurrentSplitPaneAndSurvivesStaleSplit) {
  namespace shortcuts = ahoi::shortcuts;
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  auto* const model = browser()->tab_strip_model();
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  model->ActivateTabAt(0);
  const auto split = model->AddToNewSplit(
      {0, 1}, split_tabs::SplitTabVisualData(
                  split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kToolbarButton);
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kCommandBar));
  ASSERT_TRUE(view->ahoi_modal_overlay_controller()->IsShowingAnyPanel());
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kRevealActiveTab));
  model->ActivateTabAt(1);
  auto* const expected = model->GetActiveTab();
  ASSERT_TRUE(ui_test_utils::SendKeyPressSync(
      browser(), ui::VKEY_ESCAPE, false, false, false, false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::View* const focus = view->GetFocusManager()->GetFocusedView();
    return !view->ahoi_modal_overlay_controller()->IsShowingAnyPanel() &&
           focus && ahoi::sidebar::GetOpenTabForView(focus).get() == expected;
  })) << DescribeRevealState(view, model, expected);
  EXPECT_EQ(expected, model->GetActiveTab());

  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kCommandBar));
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kSplitToggleMaximize));
  model->RemoveSplit(split);
  ASSERT_TRUE(ui_test_utils::SendKeyPressSync(
      browser(), ui::VKEY_ESCAPE, false, false, false, false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !view->ahoi_modal_overlay_controller()->IsShowingAnyPanel();
  }));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(view->CanExecuteAhoiShortcutCommand(
      shortcuts::kSplitToggleMaximize));
  EXPECT_EQ(expected, model->GetActiveTab());
}

IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       QueuedRevealDoesNotRetainClosedWindow) {
  namespace shortcuts = ahoi::shortcuts;
  auto* const original = browser()->tab_strip_model()->GetActiveWebContents();
  auto* const other = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(other, GURL("about:blank")));
  auto* const view = BrowserView::GetBrowserViewForBrowser(other);
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  auto weak_view = view->GetAsWeakPtr();
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kCommandBar));
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kRevealActiveTab));
  CloseBrowserSynchronously(other);
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(weak_view);
  EXPECT_EQ(original, browser()->tab_strip_model()->GetActiveWebContents());
}

// #106 K1: while the hidden sidebar is revealed at the window edge, its
// header action and the visibility shortcut pin it again instead of closing
// the temporary reveal.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       RevealedSidebarPinsFromHeaderActionAndShortcut) {
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  VerticalTabStripRegionView* const region = region_view();
  const auto expect_pinned = [&]() {
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return view->GetAhoiSidebarPresentationMode() == Mode::kDocked &&
             sidebar()->GetVisible();
    }));
    EXPECT_FALSE(region->IsAhoiSidebarEdgeRevealed());
    EXPECT_FALSE(region->IsAhoiSidebarHidden());
    // Pinned, the action hides the sidebar again and is named that way.
    EXPECT_FALSE(FindPinSidebarButton(sidebar()));
    RunFor(3 * ahoi::visual_style::kSidebarEdgeRevealHideDelay);
    EXPECT_TRUE(sidebar()->GetVisible());
  };

  ASSERT_NO_FATAL_FAILURE(RevealWithPointerAndFocusOutside());
  views::Button* const pin = FindPinSidebarButton(sidebar());
  ASSERT_TRUE(pin);
  views::test::ButtonTestApi(pin).NotifyDefaultMouseClick();
  ASSERT_NO_FATAL_FAILURE(expect_pinned());

  ASSERT_NO_FATAL_FAILURE(RevealWithPointerAndFocusOutside());
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(
      ahoi::shortcuts::kToggleSidebarVisibility));
  ASSERT_NO_FATAL_FAILURE(expect_pinned());
}

// #117 K5: "Alle Ordner einklappen" closes the nested folders of the
// Workspace through the command the View menu and the command bar run, and
// every tab stays open and active as it was.
IN_PROC_BROWSER_TEST_F(AhoiSidebarEdgeRevealMenuBrowserTest,
                       CollapseAllFoldersKeepsEveryTab) {
  namespace shortcuts = ahoi::shortcuts;
  using Result = ahoi::tab_tree::TabTreeStore::Result;
  auto* const view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->IsAhoiBrowserSurface());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  auto* const model = browser()->tab_strip_model();
  auto* const bridge =
      ahoi::SessionBridgeFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(bridge);
  auto* const store = bridge->tab_tree_store();
  auto* const deep_tab = model->GetActiveTab();
  const auto deep_id = bridge->SaveTabAtWorkspaceRoot(browser(), deep_tab);
  ASSERT_TRUE(deep_id);
  base::Uuid outer;
  base::Uuid inner;
  ASSERT_EQ(Result::kOk, store->CreateFolderAroundNode(
      *deep_id, u"Outer", base::Time::Now(), &outer));
  ASSERT_EQ(Result::kOk, store->CreateFolderAroundNode(
      *deep_id, u"Inner", base::Time::Now(), &inner));
  chrome::AddTabAt(browser(), GURL("about:blank"), -1, /*foreground=*/true);
  auto* const other_tab = model->GetActiveTab();
  const auto other_id = bridge->SaveTabAtWorkspaceRoot(browser(), other_tab);
  ASSERT_TRUE(other_id);
  base::Uuid other;
  ASSERT_EQ(Result::kOk, store->CreateFolderAroundNode(
      *other_id, u"Other", base::Time::Now(), &other));
  chrome::AddTabAt(browser(), GURL("about:blank"), -1, /*foreground=*/true);
  auto* const loose_tab = model->GetActiveTab();
  ASSERT_EQ(3, model->count());

  auto* const tree = FindDescendant<ahoi::sidebar::SidebarTreeView>(sidebar());
  ASSERT_TRUE(tree);
  for (tabs::TabInterface* tab : {deep_tab, other_tab}) {
    model->ActivateTabAt(model->GetIndexOfTab(tab));
    ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kRevealActiveTab));
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tree->GetMaterializedRowForTesting(*deep_id) &&
           tree->GetMaterializedRowForTesting(*other_id);
  }));
  model->ActivateTabAt(model->GetIndexOfTab(loose_tab));

  EXPECT_TRUE(
      view->CanExecuteAhoiShortcutCommand(shortcuts::kCollapseAllFolders));
  ASSERT_TRUE(view->HandleAhoiShortcutCommand(shortcuts::kCollapseAllFolders));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !tree->GetMaterializedRowForTesting(*deep_id) &&
           !tree->GetMaterializedRowForTesting(inner) &&
           !tree->GetMaterializedRowForTesting(*other_id);
  }));
  EXPECT_TRUE(tree->GetMaterializedRowForTesting(outer));
  EXPECT_TRUE(tree->GetMaterializedRowForTesting(other));
  // Nothing closed, nothing moved, the active tab stays.
  ASSERT_EQ(3, model->count());
  EXPECT_EQ(deep_tab, model->GetTabAtIndex(0));
  EXPECT_EQ(other_tab, model->GetTabAtIndex(1));
  EXPECT_EQ(loose_tab, model->GetActiveTab());
  for (const base::Uuid& id : {outer, inner, *deep_id, other, *other_id}) {
    ahoi::tab_tree::TreeNode node;
    ASSERT_EQ(Result::kOk, store->GetNode(id, &node));
    EXPECT_FALSE(node.tombstone);
  }
  // With every folder closed there is nothing left to collapse.
  EXPECT_FALSE(view->HandleAhoiShortcutCommand(shortcuts::kCollapseAllFolders));
  EXPECT_EQ(3, model->count());
}
