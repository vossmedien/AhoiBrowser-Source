// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/keyboard_shortcuts_catalog.h"

#include <utility>

#include "base/strings/string_number_conversions.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace ahoi::shortcuts {
namespace {


ui::Accelerator Key(ui::KeyboardCode key, int modifiers) {
  return ui::Accelerator(key, modifiers);
}

ShortcutCommand Command(std::string id,
                        ShortcutCategory category,
                        std::u16string de,
                        std::u16string en,
                        std::vector<ui::Accelerator> defaults,
                        bool rebindable = true) {
  return ShortcutCommand{.id = std::move(id),
                         .category = category,
                         .title_de = std::move(de),
                         .title_en = std::move(en),
                         .defaults = std::move(defaults),
                         .rebindable = rebindable};
}

std::vector<ShortcutCommand> BuildCatalog() {
  constexpr int kCmd = ui::EF_COMMAND_DOWN;
  constexpr int kCtrl = ui::EF_CONTROL_DOWN;
  constexpr int kAlt = ui::EF_ALT_DOWN;
  constexpr int kShift = ui::EF_SHIFT_DOWN;
  std::vector<ShortcutCommand> catalog;
  catalog.push_back(Command(kCommandBar, ShortcutCategory::kBrowser,
                            u"Command Bar öffnen", u"Open the command bar",
                            {Key(ui::VKEY_L, kCmd)}));
  catalog.push_back(Command(kCommandBarNewTab, ShortcutCategory::kBrowser,
                            u"Command Bar für neuen Tab",
                            u"Open the command bar for a new tab",
                            {Key(ui::VKEY_T, kCmd)}));
  // Next to ⌘T (new tab) and free in Chromium; ⇧⌘T keeps "Reopen closed
  // tab" (user decision, 6 October 2026).
  catalog.push_back(Command(kFocusAddressBar, ShortcutCategory::kBrowser,
                            u"Adresse bearbeiten", u"Edit the address",
                            {Key(ui::VKEY_T, kCmd | kAlt)}));
  catalog.push_back(Command(kToggleFullscreenAddressBar,
                            ShortcutCategory::kBrowser,
                            u"Adressleiste im Vollbild ein-/ausblenden",
                            u"Toggle the address bar in full screen",
                            {Key(ui::VKEY_L, kCmd | kAlt | kShift)}));
  catalog.push_back(Command(kQuickWindow, ShortcutCategory::kBrowser,
                            u"Quick Window öffnen", u"Open Quick Window",
                            {Key(ui::VKEY_SPACE, kAlt)}));
  // New in the catalog. Control+Option+Tab is layout independent (the key
  // left of 1 is "^" on German keyboards), types no character, is free in
  // Chromium and sits next to Control+Tab, which cycles tabs in order.
  // Option+Tab alone never reaches an app on macOS 27 (WORKFLOW-03 key trace
  // and a bare AppKit probe, 26 September 2026).
  catalog.push_back(Command(kSwitchToLastUsedTab, ShortcutCategory::kTab,
                            u"Zum zuletzt benutzten Tab",
                            u"Switch to the last used tab",
                            {Key(ui::VKEY_TAB, kCtrl | kAlt)}));
  // Control+T is free in Chromium on macOS; in text fields it would
  // transpose characters, which the open switcher never contains.
  catalog.push_back(Command(kTabSwitcher, ShortcutCategory::kTab,
                            u"Tabs wechseln", u"Switch tabs",
                            {Key(ui::VKEY_T, kCtrl)}));
  catalog.push_back(Command(kSaveTab, ShortcutCategory::kTab,
                            u"Tab speichern", u"Save tab",
                            {Key(ui::VKEY_D, kCmd)}));
  // #78 Z2. Shift+Option+Command keeps both free beside Chromium's ⇧⌘W
  // (close window) and Ahoi's ⌥⌘W (close all windows).
  catalog.push_back(Command(kCloseAllTabs, ShortcutCategory::kTab,
                            u"Alle Tabs schließen", u"Close all tabs",
                            {Key(ui::VKEY_W, kCmd | kAlt | kShift)}));
  catalog.push_back(Command(kToggleMuteAllTabs, ShortcutCategory::kTab,
                            u"Alle Tabs stumm oder laut",
                            u"Mute or unmute all tabs",
                            {Key(ui::VKEY_M, kCmd | kAlt | kShift)}));
  catalog.push_back(Command(kCopyTabsAsMarkdown, ShortcutCategory::kTab,
                            u"Tabs als Markdown-Liste kopieren",
                            u"Copy tabs as a Markdown list",
                            {Key(ui::VKEY_C, kCmd | kAlt | kShift)}));
  // Removes saved rows, so it has no default key; ⌘Z brings them back.
  catalog.push_back(Command(kCloseDuplicatePins, ShortcutCategory::kTab,
                            u"Doppelte gespeicherte Tabs entfernen",
                            u"Remove duplicate saved tabs", {}));
  catalog.push_back(Command(kMoveTabUp, ShortcutCategory::kTab,
                            u"Tab nach oben verschieben", u"Move tab up",
                            {Key(ui::VKEY_UP, kCmd | kAlt | kShift)}));
  catalog.push_back(Command(kMoveTabDown, ShortcutCategory::kTab,
                            u"Tab nach unten verschieben", u"Move tab down",
                            {Key(ui::VKEY_DOWN, kCmd | kAlt | kShift)}));
  catalog.push_back(Command(kGoToPinnedAddress, ShortcutCategory::kTab,
                            u"Zur angehefteten Adresse",
                            u"Go to the pinned address",
                            {Key(ui::VKEY_H, kCmd | kAlt | kShift)}));
  // Not "split.": BrowserView sends that prefix to the pane commands.
  catalog.push_back(Command(kOpenSplit, ShortcutCategory::kSplit,
                            u"Split öffnen", u"Open split view",
                            {Key(ui::VKEY_S, kCmd | kCtrl)}));
  catalog.push_back(Command(kNewGroup, ShortcutCategory::kSidebar,
                            u"Neue Gruppe", u"New group",
                            {Key(ui::VKEY_N, kCmd | kCtrl)}));
  catalog.push_back(Command(kNewGroupWithTab, ShortcutCategory::kSidebar,
                            u"Neue Gruppe mit diesem Tab",
                            u"New group with this tab",
                            {Key(ui::VKEY_G, kCmd | kCtrl)}));
  catalog.push_back(Command(kNewTabInGroup, ShortcutCategory::kSidebar,
                            u"Neuer Tab in dieser Gruppe",
                            u"New tab in this group",
                            {Key(ui::VKEY_T, kCmd | kCtrl)}));
  catalog.push_back(Command(kCloseGroup, ShortcutCategory::kSidebar,
                            u"Tabs dieser Gruppe schließen",
                            u"Close this group's tabs",
                            {Key(ui::VKEY_W, kCmd | kCtrl | kShift)}));
  catalog.push_back(Command(kToggleBookmarkShelf, ShortcutCategory::kSidebar,
                            u"Lesezeichenablage ein/aus",
                            u"Show or hide the bookmark shelf",
                            {Key(ui::VKEY_B, kCmd | kCtrl)}));
  // Chromium keeps ⌥⌘B for the manager; the entry makes it discoverable.
  catalog.push_back(Command(kOpenBookmarkManager, ShortcutCategory::kBrowser,
                            u"Lesezeichen verwalten", u"Manage bookmarks",
                            {}));
  catalog.push_back(Command(kPreviousWorkspace, ShortcutCategory::kWorkspace,
                            u"Vorheriger Workspace", u"Previous Workspace",
                            {Key(ui::VKEY_LEFT, kCmd | kAlt)}));
  catalog.push_back(Command(kNextWorkspace, ShortcutCategory::kWorkspace,
                            u"Nächster Workspace", u"Next Workspace",
                            {Key(ui::VKEY_RIGHT, kCmd | kAlt)}));
  for (int i = 1; i <= 9; ++i) {
    const std::u16string number = base::NumberToString16(i);
    catalog.push_back(Command(
        kWorkspacePrefix + base::NumberToString(i),
        ShortcutCategory::kWorkspace, u"Workspace " + number,
        u"Workspace " + number,
        {Key(static_cast<ui::KeyboardCode>(ui::VKEY_0 + i), kCtrl)}));
  }
  catalog.push_back(Command(kToggleSidebarFloating, ShortcutCategory::kSidebar,
                            u"Seitenleiste schwebend", u"Float the sidebar",
                            {Key(ui::VKEY_S, kCmd | kShift)}));
  catalog.push_back(Command(kToggleSidebarVisibility,
                            ShortcutCategory::kSidebar,
                            u"Seitenleiste ein-/ausblenden",
                            u"Show or hide the sidebar",
                            {Key(ui::VKEY_H, kCmd | kShift)}));
  catalog.push_back(Command(kSidebarDiscovery, ShortcutCategory::kSidebar,
                            u"In der Seitenleiste suchen",
                            u"Search the sidebar",
                            {Key(ui::VKEY_F, kCmd | kShift)}));
  catalog.push_back(Command(kRevealActiveTab, ShortcutCategory::kSidebar,
                            u"Aktuellen Tab in Seitenleiste zeigen",
                            u"Reveal active tab in sidebar", {}));
  // #117 K5: also in the View menu and the Workspace menu.
  catalog.push_back(Command(kCollapseAllFolders, ShortcutCategory::kSidebar,
                            u"Alle Ordner einklappen", u"Collapse all folders",
                            {}));
  catalog.push_back(Command(kSidebarUndo, ShortcutCategory::kSidebar,
                            u"Seitenleiste: Rückgängig", u"Sidebar: Undo",
                            {Key(ui::VKEY_Z, kCmd)}));
  for (int i = 1; i <= 4; ++i) {
    const std::u16string number = base::NumberToString16(i);
    catalog.push_back(Command(
        kSplitPanePrefix + base::NumberToString(i), ShortcutCategory::kSplit,
        u"Split: Bereich " + number, u"Split: pane " + number,
        {Key(static_cast<ui::KeyboardCode>(ui::VKEY_0 + i), kCmd | kCtrl)}));
  }
  catalog.push_back(Command(kSplitMovePaneLeft, ShortcutCategory::kSplit,
                            u"Split: Bereich nach links",
                            u"Split: move pane left",
                            {Key(ui::VKEY_LEFT, kCmd | kCtrl | kShift)}));
  catalog.push_back(Command(kSplitMovePaneRight, ShortcutCategory::kSplit,
                            u"Split: Bereich nach rechts",
                            u"Split: move pane right",
                            {Key(ui::VKEY_RIGHT, kCmd | kCtrl | kShift)}));
  catalog.push_back(Command(kSplitShrink, ShortcutCategory::kSplit,
                            u"Split: Teilung nach links",
                            u"Split: move divider left",
                            {Key(ui::VKEY_LEFT, kCmd | kCtrl)}));
  catalog.push_back(Command(kSplitGrow, ShortcutCategory::kSplit,
                            u"Split: Teilung nach rechts",
                            u"Split: move divider right",
                            {Key(ui::VKEY_RIGHT, kCmd | kCtrl)}));
  catalog.push_back(Command(kSplitCycleLayout, ShortcutCategory::kSplit,
                            u"Split: Anordnung wechseln",
                            u"Split: change layout",
                            {Key(ui::VKEY_L, kCmd | kCtrl)}));
  catalog.push_back(Command(kSplitToggleMaximize, ShortcutCategory::kSplit,
                            u"Split: Aktiven Bereich maximieren/wiederherstellen",
                            u"Split: maximize or restore active pane", {}));
  catalog.push_back(Command(kSplitRemove, ShortcutCategory::kSplit,
                            u"Split aufheben", u"Unsplit",
                            {Key(ui::VKEY_0, kCmd | kCtrl)}));
  catalog.push_back(Command(kSplitClosePane, ShortcutCategory::kSplit,
                            u"Split: Bereich schließen",
                            u"Split: close pane",
                            {Key(ui::VKEY_W, kCmd | kCtrl)}));
  return catalog;
}

}  // namespace

std::vector<ShortcutCommand> BuildShortcutCatalog() {
  return BuildCatalog();
}

}  // namespace ahoi::shortcuts
