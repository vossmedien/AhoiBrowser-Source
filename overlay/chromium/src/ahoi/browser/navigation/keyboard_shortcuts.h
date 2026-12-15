// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_H_
#define AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_H_

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "ui/base/accelerators/accelerator.h"

class PrefService;

#if defined(__OBJC__)
@class NSMenu;
#endif

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace ahoi::shortcuts {

// One catalog of Ahoi's keyboard commands. The accelerator registration in
// BrowserView, the menus, the command bar and the settings editor all read
// it, so a changed binding is the same everywhere.
enum class ShortcutCategory {
  kBrowser,
  kTab,
  kWorkspace,
  kSplit,
  kSidebar,
};

struct ShortcutCommand {
  std::string id;
  ShortcutCategory category;
  std::u16string title_de;
  std::u16string title_en;
  std::vector<ui::Accelerator> defaults;
  // False for a command whose key is owned elsewhere; it would be listed for
  // discovery and conflict checks only. Every catalog command is rebindable
  // today: Quick Window follows its binding as the system-wide hotkey, the
  // command bar and Save as main-menu key equivalents.
  bool rebindable = true;
};

// Stable ids. Workspace and split pane ids carry their index ("workspace.3").
inline constexpr char kSwitchToLastUsedTab[] = "tab.last-used";
inline constexpr char kPreviousWorkspace[] = "workspace.previous";
inline constexpr char kNextWorkspace[] = "workspace.next";
inline constexpr char kWorkspacePrefix[] = "workspace.";
inline constexpr char kToggleSidebarFloating[] = "sidebar.toggle-floating";
inline constexpr char kToggleSidebarVisibility[] = "sidebar.toggle-visibility";
inline constexpr char kSidebarDiscovery[] = "sidebar.discovery";
inline constexpr char kRevealActiveTab[] = "sidebar.reveal-active-tab";
inline constexpr char kCollapseAllFolders[] = "sidebar.collapse-all-folders";
inline constexpr char kSidebarUndo[] = "sidebar.undo";
inline constexpr char kSplitPanePrefix[] = "split.focus-pane-";
inline constexpr char kSplitMovePaneLeft[] = "split.move-pane-left";
inline constexpr char kSplitMovePaneRight[] = "split.move-pane-right";
inline constexpr char kSplitShrink[] = "split.ratio-left";
inline constexpr char kSplitGrow[] = "split.ratio-right";
inline constexpr char kSplitCycleLayout[] = "split.cycle-layout";
inline constexpr char kSplitToggleMaximize[] = "split.toggle-maximize";
inline constexpr char kSplitRemove[] = "split.remove";
inline constexpr char kSplitClosePane[] = "split.close-pane";
inline constexpr char kQuickWindow[] = "browser.quick-window";
// The command bar for the current tab (⌘L) and for a new tab (⌘T).
inline constexpr char kCommandBar[] = "browser.command-bar";
inline constexpr char kCommandBarNewTab[] = "browser.command-bar-new-tab";
inline constexpr char kSaveTab[] = "tab.save";
// Reveals the floating navigation and selects the address (⌥⌘T), so typing
// replaces the current page's address.
inline constexpr char kFocusAddressBar[] = "browser.focus-address-bar";
inline constexpr char kToggleFullscreenAddressBar[] =
    "browser.toggle-fullscreen-address-bar";
// The Arc-style tab switcher of the active Workspace (⌃T, user decision
// 6 October 2026).
inline constexpr char kTabSwitcher[] = "tab.switcher";
// #78 Z2: closes the temporary tabs of the active Workspace (asks from ten on;
// ⌘Z brings them back) and mutes or unmutes every tab of the window.
inline constexpr char kCloseAllTabs[] = "tab.close-all";
inline constexpr char kToggleMuteAllTabs[] = "tab.toggle-mute-all";
// #78 Z2 (P278, R04, P284, K693, K723, K726, K727, P347, K712, K715): keys
// for everyday tab-list commands that so far lived only in menus.
inline constexpr char kCopyTabsAsMarkdown[] = "tab.copy-markdown";
inline constexpr char kCloseDuplicatePins[] = "tab.close-duplicate-pins";
inline constexpr char kMoveTabUp[] = "tab.move-up";
inline constexpr char kMoveTabDown[] = "tab.move-down";
inline constexpr char kGoToPinnedAddress[] = "tab.go-to-pinned-address";
inline constexpr char kOpenSplit[] = "tab.open-split";
inline constexpr char kNewGroup[] = "group.new";
inline constexpr char kNewGroupWithTab[] = "group.new-with-tab";
inline constexpr char kNewTabInGroup[] = "group.new-tab";
inline constexpr char kCloseGroup[] = "group.close";
inline constexpr char kToggleBookmarkShelf[] = "sidebar.toggle-bookmark-shelf";
inline constexpr char kOpenBookmarkManager[] = "browser.bookmark-manager";

const std::vector<ShortcutCommand>& Catalog();
const ShortcutCommand* FindCommand(std::string_view id);
// Whether the command bar lists `command` with its current key: every
// rebindable command except opening the command bar, which is already open.
bool ShownInCommandBar(const ShortcutCommand& command);
// "workspace.3" -> 2, "split.focus-pane-1" -> 0; nullopt for other ids.
std::optional<size_t> IndexedCommandIndex(std::string_view id,
                                          std::string_view prefix);

// User changes, keyed by command id. An empty list unbinds the command; a
// command without an entry uses its defaults.
inline constexpr char kShortcutBindingsPref[] = "ahoi.shortcuts.bindings";
using Overrides = std::map<std::string, std::vector<ui::Accelerator>,
                           std::less<>>;

// macOS: updates the catalog navigation items beside the native menu command
// `anchor_tag`. Callbacks belong to the active window and must fail
// safely after it closes; execution uses the same catalog ids as the palette.
void UpdateTabNavigationMenu(
    const Overrides& overrides,
    int anchor_tag,
    base::RepeatingCallback<bool(std::string_view)> execute,
    base::RepeatingCallback<bool(std::string_view)> can_execute);

#if defined(__OBJC__)
// Called while building the static Tab menu, before Chromium's dynamic tab
// list caches its starting index. Later window/binding updates never insert.
void InitializeTabNavigationMenu(NSMenu* menu, int anchor_tag);
// The same for the View menu's catalog items (#117 K5); UpdateTabNavigationMenu
// binds them to the active window as well.
void InitializeViewMenu(NSMenu* menu, int anchor_tag);
#endif

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);
Overrides ReadOverrides(const PrefService& prefs);

std::vector<ui::Accelerator> EffectiveAccelerators(const Overrides& overrides,
                                                   std::string_view id);
// The command an accelerator currently triggers, or nullopt.
std::optional<std::string> CommandForAccelerator(
    const Overrides& overrides,
    const ui::Accelerator& accelerator);

enum class ConflictKind {
  kNone,
  // No Command/Control/Option modifier, a bare modifier key, or an Option
  // combination that types a character.
  kInvalid,
  // A fixed macOS shortcut, or one switched on in System Settings.
  kReservedBySystem,
  kOtherCommand,
  kBrowserCommand,
  kExtension,
  kNotRebindable,
};

struct Conflict {
  ConflictKind kind = ConflictKind::kNone;
  // Set for kOtherCommand.
  std::string other_command_id;

  bool operator==(const Conflict&) const = default;
};

struct ConflictSources {
  // Chromium's own browser accelerators (menu and accelerator table).
  base::RepeatingCallback<bool(const ui::Accelerator&)> is_browser_accelerator;
  // Shortcuts of enabled extensions.
  base::RepeatingCallback<bool(const ui::Accelerator&)>
      is_extension_accelerator;
  // macOS shortcuts switched on in System Settings > Keyboard > Keyboard
  // Shortcuts (symbolic hotkeys such as Mission Control's Spaces keys).
  base::RepeatingCallback<bool(const ui::Accelerator&)>
      is_system_accelerator;
};

bool IsReservedBySystem(const ui::Accelerator& accelerator);
Conflict CheckBinding(const Overrides& overrides,
                      std::string_view id,
                      const ui::Accelerator& accelerator,
                      const ConflictSources& sources);

// Each change is refused unless CheckBinding reports no conflict; nothing is
// ever overwritten silently. `conflict` receives the reason when not null.
bool SetBinding(PrefService* prefs,
                std::string_view id,
                const ui::Accelerator& accelerator,
                const ConflictSources& sources,
                Conflict* conflict);
bool Unbind(PrefService* prefs, std::string_view id);
bool ResetToDefault(PrefService* prefs, std::string_view id);
void ResetAll(PrefService* prefs);

// The command's title in the browser's language.
std::u16string CommandTitle(const ShortcutCommand& command);
// "Schließen und zurück zu „title“" in the browser's language: what Back does
// on the first page of a tab a link opened (#117 K2).
std::u16string CloseAndReturnToLabel(const std::u16string& opener_title);
// macOS notation, for example "⌃⌘L" or "⌃`".
std::string ShortcutKeyText(const ui::Accelerator& accelerator);

// While the settings editor records a new key, Ahoi's own shortcuts step
// aside so the pressed key reaches the page (Chromium pre-handles them before
// the renderer). The state expires by itself after 30 seconds.
void SetRecordingActive(bool active);
bool IsRecordingActive();

// Stable storage form, for example "cmd+shift+83" (modifiers, key code).
std::string Serialize(const ui::Accelerator& accelerator);
std::optional<ui::Accelerator> Parse(std::string_view text);

}  // namespace ahoi::shortcuts

#endif  // AHOI_BROWSER_NAVIGATION_KEYBOARD_SHORTCUTS_H_
