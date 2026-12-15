// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/navigation/keyboard_shortcut_platform_mac.h"

#import <AppKit/AppKit.h>

#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/sys_string_conversions.h"
#include "base/test/bind.h"
#include "testing/gtest/include/gtest/gtest.h"
#import "testing/gtest_mac.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace ahoi::shortcuts {
namespace {

constexpr int kLocationTag = 1001;
constexpr int kNewTabTag = 1002;
constexpr MainMenuBinding kBindings[] = {
    {kLocationTag, kCommandBar},
    {kNewTabTag, kCommandBarNewTab},
};

NSMenuItem* CommandItem(int tag, NSString* key) {
  const SEL dispatch = NSSelectorFromString(@"commandDispatch:");
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@"Item"
                                                action:dispatch
                                         keyEquivalent:key];
  item.tag = tag;
  item.keyEquivalentModifierMask = NSEventModifierFlagCommand;
  return item;
}

// A main menu like Chromium's: File > Open Location (⌘L), New Tab (⌘T), and
// a separator that shares the New Tab tag but runs nothing.
NSMenu* MainMenu() {
  NSMenu* file = [[NSMenu alloc] initWithTitle:@"File"];
  [file addItem:CommandItem(kNewTabTag, @"t")];
  [file addItem:CommandItem(kLocationTag, @"l")];
  NSMenuItem* separator = [NSMenuItem separatorItem];
  separator.tag = kNewTabTag;
  [file addItem:separator];
  NSMenu* main_menu = [[NSMenu alloc] initWithTitle:@""];
  NSMenuItem* file_item = [[NSMenuItem alloc] initWithTitle:@"File"
                                                     action:nil
                                              keyEquivalent:@""];
  file_item.submenu = file;
  [main_menu addItem:file_item];
  return main_menu;
}

NSMenuItem* Item(NSMenu* main_menu, int tag) {
  for (NSMenuItem* item in main_menu.itemArray.firstObject.submenu.itemArray) {
    if (item.tag == tag && !item.isSeparatorItem) {
      return item;
    }
  }
  return nil;
}

TEST(KeyboardShortcutPlatformMacTest, MenuKeysFollowTheBindings) {
  NSMenu* main_menu = MainMenu();
  Overrides overrides;
  overrides[kCommandBar] = {
      ui::Accelerator(ui::VKEY_K, ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN)};
  overrides[kCommandBarNewTab] = {};
  ApplyKeyEquivalentsToMenu(main_menu, overrides, kBindings);

  NSMenuItem* location = Item(main_menu, kLocationTag);
  EXPECT_NSEQ(@"k", location.keyEquivalent.lowercaseString);
  EXPECT_TRUE(location.keyEquivalentModifierMask & NSEventModifierFlagCommand);
  // Unbound: the item keeps its title but no longer claims ⌘T.
  EXPECT_NSEQ(@"", Item(main_menu, kNewTabTag).keyEquivalent);

  // Back to the defaults.
  ApplyKeyEquivalentsToMenu(main_menu, {}, kBindings);
  EXPECT_NSEQ(@"l", location.keyEquivalent.lowercaseString);
  EXPECT_EQ(NSEventModifierFlagCommand, location.keyEquivalentModifierMask);
  EXPECT_NSEQ(@"t", Item(main_menu, kNewTabTag).keyEquivalent.lowercaseString);
}

TEST(KeyboardShortcutPlatformMacTest,
     TabNavigationMenuUsesCatalogBindingsAndCurrentWindowCallbacks) {
  NSApplication* app = [NSApplication sharedApplication];
  NSMenu* previous_menu = app.mainMenu;
  base::ScopedClosureRunner restore_menu(base::BindLambdaForTesting(
      [previous_menu]() mutable { NSApp.mainMenu = previous_menu; }));
  NSMenu* menu = MainMenu();
  InitializeTabNavigationMenu(menu, kNewTabTag);
  app.mainMenu = menu;
  bool available = true;
  std::string executed;
  auto execute = base::BindLambdaForTesting(
      [&executed](std::string_view command_id) {
        executed = command_id;
        return true;
      });
  std::string blocked_command;
  auto can_execute = base::BindLambdaForTesting(
      [&available, &blocked_command](std::string_view id) {
        return available && id != blocked_command;
      });
  Overrides overrides;
  overrides[kSwitchToLastUsedTab] = {
      ui::Accelerator(ui::VKEY_J, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN)};
  UpdateTabNavigationMenu(overrides, kNewTabTag, execute, can_execute);
  NSMenu* file = menu.itemArray.firstObject.submenu;
  ASSERT_EQ(7, file.numberOfItems);
  NSMenuItem* mru = [file itemAtIndex:1];
  NSMenuItem* switcher = [file itemAtIndex:2];
  EXPECT_NSEQ(base::SysUTF8ToNSString(kSwitchToLastUsedTab), mru.identifier);
  EXPECT_NSEQ(base::SysUTF16ToNSString(
                  CommandTitle(*FindCommand(kSwitchToLastUsedTab))),
              mru.title);
  EXPECT_NSEQ(@"j", mru.keyEquivalent.lowercaseString);
  EXPECT_EQ(NSEventModifierFlagControl | NSEventModifierFlagOption,
            mru.keyEquivalentModifierMask);
  EXPECT_NSEQ(@"t", switcher.keyEquivalent.lowercaseString);
  EXPECT_EQ(NSEventModifierFlagControl, switcher.keyEquivalentModifierMask);
  EXPECT_TRUE([app sendAction:mru.action to:mru.target from:mru]);
  EXPECT_EQ(kSwitchToLastUsedTab, executed);
  EXPECT_TRUE([app sendAction:switcher.action to:switcher.target from:switcher]);
  EXPECT_EQ(kTabSwitcher, executed);

  for (const auto& [index, command_id] :
       {std::pair{3, kRevealActiveTab}, std::pair{4, kSplitToggleMaximize}}) {
    NSMenuItem* item = [file itemAtIndex:index];
    EXPECT_NSEQ(base::SysUTF8ToNSString(command_id), item.identifier);
    EXPECT_NSEQ(base::SysUTF16ToNSString(CommandTitle(*FindCommand(command_id))),
                item.title);
    EXPECT_NSEQ(@"", item.keyEquivalent);
    [app sendAction:item.action to:item.target from:item];
    EXPECT_EQ(command_id, executed);
    blocked_command = command_id;
    executed.clear();
    EXPECT_FALSE([(id<NSMenuItemValidation>)item.target validateMenuItem:item]);
    [app sendAction:item.action to:item.target from:item];
    EXPECT_TRUE(executed.empty());
    blocked_command.clear();
  }

  // A closed/inactive owner must neither validate nor execute a cached item.
  available = false;
  executed.clear();
  EXPECT_FALSE([(id<NSMenuItemValidation>)mru.target validateMenuItem:mru]);
  [app sendAction:mru.action to:mru.target from:mru];
  EXPECT_TRUE(executed.empty());

  // Rebinding/window activation updates the same items. Unbinding removes
  // only the displayed key; clicking the command remains possible.
  available = true;
  overrides[kSwitchToLastUsedTab] = {};
  UpdateTabNavigationMenu(overrides, kNewTabTag, execute, can_execute);
  EXPECT_EQ(7, file.numberOfItems);
  EXPECT_EQ(mru, [file itemAtIndex:1]);
  EXPECT_NSEQ(@"", mru.keyEquivalent);
  [app sendAction:mru.action to:mru.target from:mru];
  EXPECT_EQ(kSwitchToLastUsedTab, executed);

  executed.clear();
  SetRecordingActive(true);
  EXPECT_FALSE([(id<NSMenuItemValidation>)mru.target validateMenuItem:mru]);
  [app sendAction:mru.action to:mru.target from:mru];
  SetRecordingActive(false);
  EXPECT_TRUE(executed.empty());
}

// #117 K5: "Collapse all folders" sits in the View menu and runs through
// the active window like the Tab menu's catalog items.
TEST(KeyboardShortcutPlatformMacTest, ViewMenuCarriesCollapseAllFolders) {
  constexpr int kViewAnchorTag = 1003;
  NSApplication* app = [NSApplication sharedApplication];
  NSMenu* previous_menu = app.mainMenu;
  base::ScopedClosureRunner restore_menu(base::BindLambdaForTesting(
      [previous_menu]() mutable { NSApp.mainMenu = previous_menu; }));
  NSMenu* menu = MainMenu();
  NSMenu* view = [[NSMenu alloc] initWithTitle:@"View"];
  [view addItem:CommandItem(kViewAnchorTag, @"")];
  NSMenuItem* view_item = [[NSMenuItem alloc] initWithTitle:@"View"
                                                     action:nil
                                              keyEquivalent:@""];
  view_item.submenu = view;
  [menu addItem:view_item];
  InitializeViewMenu(view, kViewAnchorTag);
  InitializeViewMenu(view, kViewAnchorTag);
  // #140: the inactive vertical-tab collapse anchor is replaced in place by
  // "Collapse all folders" and repeated initialization remains idempotent.
  EXPECT_FALSE([view itemWithTag:kViewAnchorTag]);
  ASSERT_EQ(1, view.numberOfItems);
  NSMenuItem* collapse = [view itemAtIndex:0];
  EXPECT_NSEQ(base::SysUTF8ToNSString(kCollapseAllFolders),
              collapse.identifier);
  EXPECT_NSEQ(base::SysUTF16ToNSString(
                  CommandTitle(*FindCommand(kCollapseAllFolders))),
              collapse.title);

  app.mainMenu = menu;
  std::string executed;
  bool available = true;
  UpdateTabNavigationMenu(
      {}, kNewTabTag,
      base::BindLambdaForTesting([&executed](std::string_view command_id) {
        executed = command_id;
        return true;
      }),
      base::BindLambdaForTesting(
          [&available](std::string_view) { return available; }));
  EXPECT_TRUE([app sendAction:collapse.action
                           to:collapse.target
                         from:collapse]);
  EXPECT_EQ(kCollapseAllFolders, executed);

  available = false;
  executed.clear();
  EXPECT_FALSE(
      [(id<NSMenuItemValidation>)collapse.target validateMenuItem:collapse]);
  [app sendAction:collapse.action to:collapse.target from:collapse];
  EXPECT_TRUE(executed.empty());
}

TEST(KeyboardShortcutPlatformMacTest, ReadsEnabledSymbolicHotKeysOnly) {
  // 118 "Switch to Desktop 1" moved to ⌘1 (key code 18), 60 "Select the
  // previous input source" (⌃Space, key code 49) switched off, 164 without a
  // key, and a mouse-button entry.
  NSDictionary* hotkeys = @{
    @"118" : @{
      @"enabled" : @YES,
      @"value" : @{
        @"parameters" : @[ @49, @18, @(NSEventModifierFlagCommand) ],
        @"type" : @"standard"
      }
    },
    @"60" : @{
      @"enabled" : @NO,
      @"value" : @{
        @"parameters" : @[ @32, @49, @(NSEventModifierFlagControl) ],
        @"type" : @"standard"
      }
    },
    @"164" : @{
      @"enabled" : @YES,
      @"value" : @{
        @"parameters" : @[ @65535, @65535, @0 ],
        @"type" : @"standard"
      }
    },
    @"1000" : @{
      @"enabled" : @YES,
      @"value" : @{@"parameters" : @[ @2, @2, @0 ], @"type" : @"button"}
    },
  };
  const std::vector<ui::Accelerator> enabled = EnabledSymbolicHotKeys(hotkeys);
  ASSERT_EQ(1u, enabled.size());
  EXPECT_EQ(ui::Accelerator(ui::VKEY_1, ui::EF_COMMAND_DOWN), enabled[0]);
  EXPECT_TRUE(EnabledSymbolicHotKeys(nil).empty());
}

}  // namespace
}  // namespace ahoi::shortcuts
