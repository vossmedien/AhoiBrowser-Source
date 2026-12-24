// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_VIEWS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_VIEWS_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_split_resize_area.h"
#include "ahoi/browser/ui/split_drop/pane_drop_zone.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_alert.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image_skia.h"

namespace tabs {
class TabInterface;
}

namespace ahoi::drag {
struct SidebarTabDragPayload;
}

namespace ui {
class MouseEvent;
class OSExchangeData;
}

namespace views {
class ContextMenuController;
class View;
}  // namespace views

namespace ahoi::sidebar {

enum class OpenTabDropPosition {
  kBefore = 0,
  kSplit,
  kAfter,
  // Pane-directed drops on one split-tab segment. The value names the pointed
  // edge of that pane; the shared PaneDropPlan turns it into the committed
  // order and layout. They exist only on a segment, whose bounds are exactly
  // that pane's tab strip.
  kPaneLeft,
  kPaneRight,
  kPaneTop,
  kPaneBottom,
};

// True for the four pane-directed positions above. Ordinary row ordering keeps
// using kBefore/kSplit/kAfter and never mixes with them.
bool IsPaneDropPosition(OpenTabDropPosition position);

// Shared pane zone of a tab-strip segment at `point`, or no zone in the
// neutral center. This delegates to the content-drop classifier, so a tab
// dropped on a pane's strip edge and on that pane's content edge mean the same
// thing.
std::optional<split_drop::DropZone> OpenTabPaneDropZone(
    const gfx::Point& point,
    const gfx::Rect& segment_bounds,
    std::optional<split_drop::DropZone> retained_zone = std::nullopt);

std::optional<split_drop::DropZone> PaneDropZoneForPosition(
    OpenTabDropPosition position);
OpenTabDropPosition OpenTabDropPositionForPaneZone(
    split_drop::DropZone zone);

// A pane can be detached without a second target row by dropping it on either
// outer edge of its own runtime segment. The center remains the reorder/split
// target and a non-split tab has nothing to detach.
bool CanDetachRuntimeSplitPaneOnSelfDrop(bool source_is_split,
                                         OpenTabDropPosition position);

// Drop-zone geometry of an open-tab row of `row_height`: the painted 30/40/30
// before/split/after zones, shared by hit testing and painting.
OpenTabDropPosition OpenTabDropPositionForY(int y, int row_height);

// Bounds of the #99 ring-and-stroke insertion indicator (#105) for a
// before/after drop on an open-tab row or split segment of `row_bounds` (local
// coordinates). The band is one ring tall, lies on the targeted edge inside the
// row so the row's clip never cuts the ring, and is indented by the sidebar
// tab row inset like the tree's root level.
gfx::RectF GetOpenTabInsertionIndicatorBounds(const gfx::Rect& row_bounds,
                                              bool after);

// The row edge nearest to `y`, used when the central split zone is rejected.
OpenTabDropPosition NearestOpenTabDropEdge(int y, int row_height);

// Whether a pointer at `y` keeps the `current` zone instead of switching to
// `next`: a small hysteresis around each zone boundary stops the highlight
// from flickering while the pointer rests on a boundary.
bool KeepsOpenTabDropPosition(OpenTabDropPosition current,
                              std::optional<OpenTabDropPosition> next,
                              int y,
                              int row_height);

// A composite segment keeps its durable saved-node identity when available;
// only genuinely temporary panes use Chromium's process-local tab handle.
void WriteOpenTabDragPayload(ui::OSExchangeData* data,
                             std::optional<base::Uuid> saved_node_id,
                             int runtime_tab_handle,
                             const std::u16string& fallback_title);

using RuntimeTabCallback =
    base::RepeatingCallback<void(base::WeakPtr<tabs::TabInterface>)>;
using RuntimeTabSelectionCallback = base::RepeatingCallback<
    bool(base::WeakPtr<tabs::TabInterface>, const ui::MouseEvent&)>;
using RuntimeTabThumbnailsCallback =
    base::RepeatingCallback<std::vector<gfx::ImageSkia>(
        base::WeakPtr<tabs::TabInterface>)>;
using RuntimeTabHoverCallback = base::RepeatingCallback<
    void(base::WeakPtr<tabs::TabInterface>, views::View*, bool)>;
using RuntimeTabDragStateCallback =
    base::RepeatingCallback<void(std::optional<int>)>;
using SavedTabDragStateCallback =
    base::RepeatingCallback<void(std::optional<base::Uuid>)>;
using SidebarDropTargetClaimCallback =
    base::RepeatingCallback<void(views::View*)>;
using CanDropOnRuntimeTabCallback =
    base::RepeatingCallback<bool(std::optional<base::Uuid>,
                                 std::optional<int>,
                                 base::WeakPtr<tabs::TabInterface>,
                                 OpenTabDropPosition)>;
using DropOnRuntimeTabCallback =
    base::RepeatingCallback<bool(std::optional<base::Uuid>,
                                 std::optional<int>,
                                 base::WeakPtr<tabs::TabInterface>,
                                 OpenTabDropPosition)>;

ui::ImageModel GetLiveTabFavicon(tabs::TabInterface* tab);
// Empty until the page's own favicon is known; GetLiveTabFavicon() returns
// Chromium's default icon before that.
ui::ImageModel GetLoadedTabFavicon(tabs::TabInterface* tab);

std::unique_ptr<views::View> CreateOpenTabRowView(
    tabs::TabInterface* tab,
    std::optional<base::Uuid> saved_node_id,
    ui::ImageModel favicon,
    std::optional<tabs::TabAlert> media_alert,
    std::u16string status_text,
    bool active,
    bool sleeping,
    bool drag_enabled,
    RuntimeTabCallback activate_callback,
    RuntimeTabCallback close_callback,
    RuntimeTabThumbnailsCallback thumbnails_callback,
    RuntimeTabHoverCallback hover_callback,
    SavedTabDragStateCallback saved_drag_state_callback,
    RuntimeTabDragStateCallback drag_state_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback,
    CanDropOnRuntimeTabCallback can_drop_callback,
    DropOnRuntimeTabCallback drop_callback,
    views::ContextMenuController* context_menu_controller,
    ui::ImageModel origin_badge = {},
    bool bookmarked = false,
    RuntimeTabSelectionCallback selection_callback = {},
    // Shows a leading "(3)" of the page title as an unread badge
    // (appearance::kSidebarUnreadBadgeEnabledPref).
    bool show_unread_badge = false,
    // Shown instead of the tab's own title unless empty (GetOpenTabLook()).
    std::u16string known_title = {});

base::WeakPtr<tabs::TabInterface> GetOpenTabForView(views::View* view);
std::optional<base::Uuid> GetSavedNodeForOpenTabView(views::View* view);
void SetOpenTabSearchSelected(views::View* view, bool selected);
void SetOpenTabMultiSelected(views::View* view, bool active, bool selected);
// Updates the active presentation (including Workspace active pill and icon
// ink) of every OpenTabRowView below `root` in place without rebuilding rows.
void UpdateOpenTabRowsActiveState(views::View* root,
                                  const tabs::TabInterface* active_tab,
                                  bool reduced_motion = false);
class SidebarSelectionSlide;
SidebarSelectionSlide* OpenTabsSelectionSlide(views::View* view);
bool IsOpenTabRowActive(const views::View* view);

// Marks a row created by CreateOpenTabRowView() as one pane of a composite
// split row. Returns false when `view` is not a runtime tab row.
bool SetOpenTabSplitSegmentPresentation(views::View* view);

std::unique_ptr<views::View> CreateOpenTabSplitRowView(
    std::vector<std::unique_ptr<views::View>> tabs,
    split_tabs::SplitTabVisualData visual_data,
    SidebarSplitResizeCallback resize_callback = {});

using DropSavedNodeToTemporaryCallback =
    base::RepeatingCallback<bool(const base::Uuid&)>;
using CanDropOpenTabToTemporaryCallback =
    base::RepeatingCallback<bool(const drag::SidebarTabDragPayload&)>;
using DropOpenTabToTemporaryCallback =
    base::RepeatingCallback<bool(const drag::SidebarTabDragPayload&)>;
std::unique_ptr<views::View> CreateOpenTabsDropTargetView(
    DropSavedNodeToTemporaryCallback callback);
std::unique_ptr<views::View> CreateOpenTabsDropTargetView(
    CanDropOpenTabToTemporaryCallback can_drop_callback,
    DropOpenTabToTemporaryCallback drop_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback = {});
void SetOpenTabsDropTargetAcceptingTab(views::View* view, bool accepting);
// #78 P313 and #79: a double click on the empty part of the open tabs opens
// a new tab, and links, files or bookmarks dropped there open as tabs.
struct OpenTabsAreaActions {
  OpenTabsAreaActions();
  OpenTabsAreaActions(const OpenTabsAreaActions&);
  OpenTabsAreaActions& operator=(const OpenTabsAreaActions&);
  ~OpenTabsAreaActions();

  base::RepeatingClosure open_new_tab;
  base::RepeatingCallback<bool(const ui::OSExchangeData&)> drop_external;
};
void SetOpenTabsAreaActions(views::View* view, OpenTabsAreaActions actions);
void ClearOpenTabsDropTargetHighlight(views::View* view);
bool IsOpenTabsDropTargetAcceptingTabForTesting(const views::View* view);
bool IsOpenTabsDropTargetHighlightedForTesting(const views::View* view);

// Clears drop state only from known runtime-tab rows below `root`. No generic
// Views drag lifecycle callbacks are invoked. `except` retains the one surface
// that just claimed the pointer.
void ClearOpenTabRowDropTargetPresentation(views::View* root,
                                           views::View* except = nullptr);

using CreateGroupForSavedNodeCallback =
    base::RepeatingCallback<bool(const base::Uuid&)>;
using CreateGroupForRuntimeTabCallback = base::RepeatingCallback<bool(int)>;
std::unique_ptr<views::View> CreateNewGroupDropTargetView(
    CreateGroupForSavedNodeCallback node_callback,
    CreateGroupForRuntimeTabCallback runtime_tab_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback = {});
void SetNewGroupDropTargetVisible(views::View* view, bool visible);
void ClearNewGroupDropTargetHighlight(views::View* view);

// Creates the same native presentation without consulting ResourceBundle.
// Focused Views tests use this to keep visual regressions independent from the
// much larger Chrome resource pack.
std::unique_ptr<views::View> CreateNewGroupDropTargetViewForTesting(
    std::u16string label);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_VIEWS_H_
