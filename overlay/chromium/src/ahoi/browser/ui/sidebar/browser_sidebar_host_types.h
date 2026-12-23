// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_TYPES_H_
#define AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_TYPES_H_

#include <optional>

#include "base/uuid.h"

class BrowserWindowInterface;
class Profile;
class SessionID;
class TabStripModel;

namespace bookmarks {
class BookmarkModel;
}

namespace favicon {
class FaviconService;
}
namespace history {
class HistoryService;
}
namespace views {
class BubbleDialogDelegate;
class Button;
class ImageButton;
class LabelButton;
class MenuRunner;
class ScrollView;
class RadioButton;
class Textfield;
class Widget;
}  // namespace views

namespace ahoi {
class CommandService;
class ModalOverlayController;
struct CommandItem;
}  // namespace ahoi

namespace ahoi::sidebar {

class CachedTabThumbnail;
struct SidebarDiscoveryItem;
class SidebarDiscoveryModel;
class SidebarMediaOverlayView;
class SidebarTreeView;
class BrowserSidebarHostView;

// WS-ISO-05: live hosts that can receive a drag from another Profile.
void TrackBrowserSidebarHostForCrossLevelDrop(BrowserSidebarHostView* host,
                                              bool live);
// Arms those of another Profile than `source`'s drag; nullptr disarms.
void UpdateBrowserSidebarCrossLevelDropTargets(BrowserSidebarHostView* source);
// WS-ISO-04: `target`'s sidebar takes `source`'s presentation in a
// hand-over between Profiles (session::SetHandOverPresentationHook).
void HandOverBrowserSidebarPresentation(BrowserWindowInterface* source,
                                        BrowserWindowInterface* target);

enum SidebarContextMenuCommand {
  kActivateNode = 1,
  kToggleGroupExpanded,
  kCreateRootGroup,
  kCreateSubgroup,
  kCreateGroupAroundNode,
  kDuplicateNode,
  kRenameNode,
  kDeleteNode,
  kSeparateSplit,
  kSaveTemporaryTab,
  kKeepOpenOnly,
  kCloseRuntimeTab,
  kSplitSideBySide,
  kSplitStacked,
  kReverseSplit,
  kCustomizeGroup,
  kCopyAllLinks,
  kMoveTo,
  kCreateWorkspace,
  kDuplicateWorkspace,
  kEditWorkspace,
  kDeleteWorkspace,
  kToggleFloatingSidebar,
  kToggleSidebarVisibility,
  kRestoreSidebar,
  kSleepTab,
  kWakeTab,
  kToggleNeverSleep,
  kArchiveTemporaryTab,
  kArchiveList,
  kArchivePolicy,
  kRestoreArchiveOriginal,
  kRestoreArchiveElsewhere,
  kGoToSavedHome,
  kSetSavedHome,
  kCopyActivePageLink,
  kCopyActivePageMarkdownLink,
  kOpenActivePageInReadingMode,
  kConvertWorkspaceToIsolated,
  kMergeWorkspace,
  kArrangeSplit,
  kOpenBookmarkManager,
  kToggleUnreadBadges,
  // #59 K2: the sidebar at the window's right edge.
  kToggleSidebarPosition,
  // #110: the compact menus' submenus and their way to the settings page.
  kOpenAhoiSettings,
  kWorkspaceMoreMenu,
  kWorkspaceArchiveMenu,
  kWorkspaceViewMenu,
  kPauseMediaMenu,
  kSplitMenu,
  kHomeAddressMenu,
  // #110: the tab menu's "Mehr ›".
  kTabMoreMenu,
  // #117 K5: closes every folder of the shown Workspace, nested ones too.
  kCollapseAllFolders,
  // SITEGROUPS: a tab's submenu; its rows belong to sidebar_site_groups.h.
  kSiteGroupMenu,
  kLastSidebarContextMenuCommand,
};

// Below the existing dynamic menu ranges.
enum SidebarFavoriteCommand {
  kToggleBookmarkShelf = 60,
  kToggleFavorite,
  kMoveFavoriteEarlier,
  kMoveFavoriteLater,
  kAddCurrentFavorite,
  kToggleFavoritesSection,
};
static_assert(static_cast<int>(kLastSidebarContextMenuCommand) <=
              static_cast<int>(kToggleBookmarkShelf));

// ADR 0011 WS-ISO-18: pauses the audio of another Profile's Workspace from
// the Workspace menu; below the merge targets, at most 99.
constexpr int kPauseOtherProfileMediaCommandBase = 400;
// ADR 0012 (handoff 080): "Zusammenführen mit" the Workspace at this index
// of the menu's Workspace list; below the archive policies, at most 99.
constexpr int kMergeWorkspaceCommandBase = 500;
constexpr int kArchivePolicyCommandBase = 600;

// ADR 0011 step 2, in a fully separated Workspace's window: loads the main
// Profile when its Workspaces are not known yet, or presents the main window
// with one of its Workspaces. Between the archive policies (600..604) and
// the separated Workspaces; at most 99 items each.
constexpr int kOpenMainWorkspacesCommand = 700;
// ADR 0015 (#30): "Verknüpfung lösen", the "Mit Profil verknüpfen" submenu
// and its separated Profiles (at most 89), below the main Workspaces.
constexpr int kUnlinkWorkspaceCommand = 708;
constexpr int kLinkWorkspaceSubmenuCommand = 709;
constexpr int kLinkWorkspaceToProfileCommandBase = 710;
constexpr int kOpenMainWorkspaceCommandBase = 800;
// Presents a fully separated Workspace's window; below the Workspace range.
constexpr int kOpenIsolatedWorkspaceCommandBase = 900;
constexpr int kActivateWorkspaceCommandBase = 1000;
// ADR 0011 WS-ISO-05: "Move to" another Profile's Workspace; at most 99,
// above the Workspace activations and below the destinations.
// ⌘/⇧-click multi-selection menu: fixed actions, then one "Move to" item per
// Workspace (at most 89), above the activations and below cross-level moves.
constexpr int kMultiOpenInSplitCommand = 1800;
constexpr int kMultiCloseTabsCommand = 1801;
constexpr int kMultiArchiveCommand = 1802;
constexpr int kMultiClearSelectionCommand = 1803;
// #59 K5: the tidy dialog around the selection, named from its pages.
constexpr int kMultiNewFolderCommand = 1804;
constexpr int kMultiDeleteCommand = 1805;
constexpr int kMultiMoveSubmenuCommand = 1809;
constexpr int kMultiMoveToWorkspaceCommandBase = 1810;
constexpr int kCrossLevelMoveCommandBase = 1900;
constexpr int kMoveToDestinationCommandBase = 2000;
// The persistent tree supports far more than one thousand folders. Keep
// submenu identifiers well above the destination range so a large workspace
// cannot make a destination look like a submenu command.
constexpr int kMoveToWorkspaceSubmenuCommandBase = 1000000;

struct ContextMoveDestination {
  base::Uuid workspace_id;
  std::optional<base::Uuid> folder_id;
};

enum class ContextMenuScope {
  kNone = 0,
  kTree,
  kWorkspace,
  kOpenTab,
  kArchive,
  kMultiSelection,
};

enum class PendingGroupAction {
  kNone = 0,
  kWrapNode,
  kWrapTemporaryTab,
  kCreateFolder,
  kEditFolder,
};

enum class PendingWorkspaceAction {
  kNone = 0,
  kCreate,
  kDuplicate,
  kEdit,
  kDelete,
  // ADR 0011 step 2 (handoff 052).
  kConvertToIsolated,
  // ADR 0012 (handoff 080).
  kMerge,
  // ADR 0015 (#30): "Mit Profil verknüpfen …" and "Verknüpfung lösen".
  kLinkToProfile,
  kUnlinkFromProfile,
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_TYPES_H_
