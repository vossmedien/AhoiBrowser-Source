// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/navigation/keyboard_shortcut_platform_mac.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <utility>

#include "base/apple/foundation_util.h"
#include "base/containers/span.h"
#include "base/strings/sys_string_conversions.h"
#import "ui/base/accelerators/platform_accelerator_cocoa.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_code_conversion_mac.h"
#include "ui/events/keycodes/keyboard_codes.h"

// The menu retains its target through representedObject, while the callbacks
// hold only a weak BrowserView. No app-wide raw window pointer or key synthesis.
@interface AhoiTabNavigationMenuTarget : NSObject <NSMenuItemValidation>
- (instancetype)initWithExecute:
                    (base::RepeatingCallback<bool(std::string_view)>)execute
                     canExecute:
                         (base::RepeatingCallback<bool(std::string_view)>)canExecute;
- (void)activateTabNavigation:(NSMenuItem*)item;
@end

@implementation AhoiTabNavigationMenuTarget {
  base::RepeatingCallback<bool(std::string_view)> _execute;
  base::RepeatingCallback<bool(std::string_view)> _canExecute;
}

- (instancetype)initWithExecute:
                    (base::RepeatingCallback<bool(std::string_view)>)execute
                     canExecute:
                         (base::RepeatingCallback<bool(std::string_view)>)canExecute {
  if ((self = [super init])) {
    _execute = std::move(execute);
    _canExecute = std::move(canExecute);
  }
  return self;
}

- (BOOL)validateMenuItem:(NSMenuItem*)item {
  return item.action == @selector(activateTabNavigation:) && _execute &&
         !ahoi::shortcuts::IsRecordingActive() && _canExecute &&
         _canExecute.Run(base::SysNSStringToUTF8(item.identifier));
}

- (void)activateTabNavigation:(NSMenuItem*)item {
  if ([self validateMenuItem:item] && _execute) {
    _execute.Run(base::SysNSStringToUTF8(item.identifier));
  }
}
@end

namespace ahoi::shortcuts {

namespace {

// com.apple.symbolichotkeys stores 65535 for an entry without a key.
constexpr NSInteger kNoKeyCode = 0xFFFF;
constexpr const char* kTabNavigationCommands[] = {
    kSwitchToLastUsedTab, kTabSwitcher, kRevealActiveTab, kSplitToggleMaximize};
// #117 K5: catalog items in the View menu.
constexpr const char* kViewMenuCommands[] = {kCollapseAllFolders};

bool SameKey(const ui::Accelerator& a, const ui::Accelerator& b) {
  constexpr int kMask = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                        ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;
  return a.key_code() == b.key_code() &&
         (a.modifiers() & kMask) == (b.modifiers() & kMask);
}

// Only keys AppKit can show as a key equivalent; others clear the item.
bool HasKeyEquivalent(const ui::Accelerator& accelerator) {
  unichar shifted = 0;
  unichar character = 0;
  return ui::MacKeyCodeForWindowsKeyCode(accelerator.key_code(), 0, &shifted,
                                         &character) != -1;
}

void SetKeyEquivalent(NSMenuItem* item,
                      const std::vector<ui::Accelerator>& keys) {
  if (keys.empty() || !HasKeyEquivalent(keys.front())) {
    item.keyEquivalent = @"";
    item.keyEquivalentModifierMask = 0;
    return;
  }
  KeyEquivalentAndModifierMask* equivalent =
      ui::GetKeyEquivalentAndModifierMaskFromAccelerator(keys.front());
  item.keyEquivalent = equivalent.keyEquivalent ?: @"";
  item.keyEquivalentModifierMask = equivalent.modifierMask;
}

NSMenuItem* FindNativeCommand(NSMenu* menu, int tag) {
  for (NSMenuItem* item in menu.itemArray) {
    if (item.hasSubmenu) {
      if (NSMenuItem* match = FindNativeCommand(item.submenu, tag)) {
        return match;
      }
    } else if (item.tag == tag &&
               item.action == NSSelectorFromString(@"commandDispatch:")) {
      return item;
    }
  }
  return nil;
}

NSMenuItem* FindTabNavigationItem(NSMenu* menu, const char* command_id) {
  NSString* identifier = base::SysUTF8ToNSString(command_id);
  for (NSMenuItem* item in menu.itemArray) {
    if ([item.identifier isEqualToString:identifier] &&
        item.action == @selector(activateTabNavigation:)) {
      return item;
    }
  }
  return nil;
}

// The View menu items, wherever the main menu holds them.
NSMenuItem* FindCatalogItemInTree(NSMenu* menu, const char* command_id) {
  if (NSMenuItem* item = FindTabNavigationItem(menu, command_id)) {
    return item;
  }
  for (NSMenuItem* item in menu.itemArray) {
    if (item.hasSubmenu) {
      if (NSMenuItem* match = FindCatalogItemInTree(item.submenu, command_id)) {
        return match;
      }
    }
  }
  return nil;
}

void InsertCatalogItems(NSMenu* root,
                        int anchor_tag,
                        base::span<const char* const> commands) {
  NSMenuItem* anchor = FindNativeCommand(root, anchor_tag);
  if (!anchor) {
    return;
  }
  NSMenu* menu = anchor.menu;
  NSInteger index = [menu indexOfItem:anchor] + 1;
  for (const char* command_id : commands) {
    NSMenuItem* item = FindTabNavigationItem(menu, command_id);
    if (!item) {
      item = [[NSMenuItem alloc] initWithTitle:@""
                                      action:@selector(activateTabNavigation:)
                               keyEquivalent:@""];
      item.identifier = base::SysUTF8ToNSString(command_id);
      [menu insertItem:item atIndex:index];
    }
    item.title =
        base::SysUTF16ToNSString(CommandTitle(*FindCommand(command_id)));
    SetKeyEquivalent(item, EffectiveAccelerators({}, command_id));
    ++index;
  }
}

}  // namespace

void InitializeTabNavigationMenu(NSMenu* root, int anchor_tag) {
  InsertCatalogItems(root, anchor_tag, kTabNavigationCommands);
}

void InitializeViewMenu(NSMenu* root, int anchor_tag) {
  NSMenuItem* anchor = FindNativeCommand(root, anchor_tag);
  InsertCatalogItems(root, anchor_tag, kViewMenuCommands);
  // #140: Ahoi's sidebar ignores Chromium's vertical-tab collapse state
  // (VerticalTabStripRegionView forces collapsed = false), so the anchor item
  // (IDC_TOGGLE_VERTICAL_TABS_COLLAPSE) has no effect and is removed once
  // Ahoi's View-menu item has taken its place.
  if (anchor && anchor.menu) {
    [anchor.menu removeItem:anchor];
  }
}

void UpdateTabNavigationMenu(
    const Overrides& overrides,
    int anchor_tag,
    base::RepeatingCallback<bool(std::string_view)> execute,
    base::RepeatingCallback<bool(std::string_view)> can_execute) {
  NSMenuItem* anchor = FindNativeCommand(NSApp.mainMenu, anchor_tag);
  if (!anchor) {
    return;
  }
  AhoiTabNavigationMenuTarget* target = [[AhoiTabNavigationMenuTarget alloc]
      initWithExecute:std::move(execute)
           canExecute:std::move(can_execute)];
  for (const char* command_id : kTabNavigationCommands) {
    if (NSMenuItem* item = FindTabNavigationItem(anchor.menu, command_id)) {
      item.target = target;
      item.representedObject = target;
      SetKeyEquivalent(item, EffectiveAccelerators(overrides, command_id));
    }
  }
  for (const char* command_id : kViewMenuCommands) {
    if (NSMenuItem* item = FindCatalogItemInTree(NSApp.mainMenu, command_id)) {
      item.target = target;
      item.representedObject = target;
      SetKeyEquivalent(item, EffectiveAccelerators(overrides, command_id));
    }
  }
}

void ApplyKeyEquivalentsToMenu(NSMenu* menu,
                               const Overrides& overrides,
                               base::span<const MainMenuBinding> bindings) {
  const SEL dispatch = NSSelectorFromString(@"commandDispatch:");
  for (NSMenuItem* item in menu.itemArray) {
    if (item.hasSubmenu) {
      ApplyKeyEquivalentsToMenu(item.submenu, overrides, bindings);
      continue;
    }
    // Separators share tags with commands (the Bookmarks menu); only items
    // that run a command take its key.
    if (item.action != dispatch) {
      continue;
    }
    for (const MainMenuBinding& binding : bindings) {
      if (item.tag == binding.menu_tag) {
        SetKeyEquivalent(item,
                         EffectiveAccelerators(overrides, binding.command_id));
      }
    }
  }
}

void ApplyMainMenuKeyEquivalents(const Overrides& overrides,
                                 base::span<const MainMenuBinding> bindings) {
  if (NSMenu* main_menu = NSApp.mainMenu) {
    ApplyKeyEquivalentsToMenu(main_menu, overrides, bindings);
  }
}

std::vector<ui::Accelerator> EnabledSymbolicHotKeys(NSDictionary* hotkeys) {
  std::vector<ui::Accelerator> accelerators;
  for (id hotkey_id in hotkeys) {
    NSDictionary* entry =
        base::apple::ObjCCast<NSDictionary>(hotkeys[hotkey_id]);
    NSNumber* enabled = base::apple::ObjCCast<NSNumber>(entry[@"enabled"]);
    if (!enabled.boolValue) {
      continue;
    }
    NSDictionary* value = base::apple::ObjCCast<NSDictionary>(entry[@"value"]);
    NSString* type = base::apple::ObjCCast<NSString>(value[@"type"]);
    NSArray* parameters = base::apple::ObjCCast<NSArray>(value[@"parameters"]);
    if (![type isEqualToString:@"standard"] || parameters.count < 3) {
      continue;
    }
    NSNumber* key_code = base::apple::ObjCCast<NSNumber>(parameters[1]);
    NSNumber* flags = base::apple::ObjCCast<NSNumber>(parameters[2]);
    if (!key_code || !flags || key_code.integerValue < 0 ||
        key_code.integerValue >= kNoKeyCode) {
      continue;
    }
    const ui::KeyboardCode key =
        ui::KeyboardCodeFromKeyCode(key_code.unsignedShortValue);
    if (key == ui::VKEY_UNKNOWN) {
      continue;
    }
    const NSUInteger mask = flags.unsignedIntegerValue;
    int modifiers = 0;
    if (mask & NSEventModifierFlagShift) {
      modifiers |= ui::EF_SHIFT_DOWN;
    }
    if (mask & NSEventModifierFlagControl) {
      modifiers |= ui::EF_CONTROL_DOWN;
    }
    if (mask & NSEventModifierFlagOption) {
      modifiers |= ui::EF_ALT_DOWN;
    }
    if (mask & NSEventModifierFlagCommand) {
      modifiers |= ui::EF_COMMAND_DOWN;
    }
    accelerators.emplace_back(key, modifiers);
  }
  return accelerators;
}

bool IsEnabledSystemHotKey(const ui::Accelerator& accelerator) {
  NSDictionary* domain = [NSUserDefaults.standardUserDefaults
      persistentDomainForName:@"com.apple.symbolichotkeys"];
  NSDictionary* hotkeys =
      base::apple::ObjCCast<NSDictionary>(domain[@"AppleSymbolicHotKeys"]);
  const std::vector<ui::Accelerator> enabled = EnabledSymbolicHotKeys(hotkeys);
  return std::ranges::any_of(enabled, [&](const ui::Accelerator& system) {
    return SameKey(system, accelerator);
  });
}

}  // namespace ahoi::shortcuts
