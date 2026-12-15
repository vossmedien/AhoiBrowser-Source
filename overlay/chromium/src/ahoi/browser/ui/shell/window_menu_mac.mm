// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/shell/window_menu_mac.h"

#import <AppKit/AppKit.h>

#include "base/i18n/icubridge/default_icu_locale.h"

namespace ahoi::window_level {
namespace {

NSMenuItem* CommandItem(NSString* title,
                        int command,
                        NSString* key,
                        NSEventModifierFlags modifiers) {
  NSMenuItem* item = [[NSMenuItem alloc]
      initWithTitle:title
             action:NSSelectorFromString(@"commandDispatch:")
      keyEquivalent:key];
  item.keyEquivalentModifierMask = modifiers;
  item.tag = command;
  return item;
}

}  // namespace

void AddWindowMenuItems(NSMenu* window_menu,
                        int anchor_tag,
                        int always_on_top_command,
                        int merge_all_windows_command) {
  const NSInteger anchor = [window_menu indexOfItemWithTag:anchor_tag];
  if (anchor < 0 || [window_menu itemWithTag:always_on_top_command]) {
    return;
  }
  const bool german =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  // Control+Command+A is free in Chromium's menus and key tables, in Ahoi's
  // shortcut catalog and in the macOS standard shortcuts. Control+Command+P
  // is not: Chromium's key table (checked before the menu) creates a tab
  // group with it.
  NSMenuItem* always_on_top = CommandItem(
      german ? @"Immer im Vordergrund" : @"Keep on Top", always_on_top_command,
      @"a", NSEventModifierFlagCommand | NSEventModifierFlagControl);
  NSMenuItem* merge = CommandItem(
      german ? @"Alle Fenster zusammenführen" : @"Merge All Windows",
      merge_all_windows_command, @"", 0);
  NSInteger index = anchor + 1;
  [window_menu insertItem:NSMenuItem.separatorItem atIndex:index++];
  [window_menu insertItem:always_on_top atIndex:index++];
  [window_menu insertItem:merge atIndex:index];
}

}  // namespace ahoi::window_level
