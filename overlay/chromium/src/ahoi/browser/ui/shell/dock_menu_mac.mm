// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/shell/dock_menu_mac.h"

#import <AppKit/AppKit.h>

#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/shell/workspace_window.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/sys_string_conversions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"

namespace {

// The entries of the menu AppKit shows right now; a new Dock menu replaces
// them. An item carries its index as tag and its Workspace id as represented
// object, so a stale item never opens another Workspace.
std::vector<ahoi::workspace_window::DockEntry>& CurrentEntries() {
  static base::NoDestructor<std::vector<ahoi::workspace_window::DockEntry>>
      entries;
  return *entries;
}

// Marks the section's header, so the section can be found again in a menu
// AppKit still holds.
NSString* const kSectionMarker = @"ahoi.dock.workspaces";

}  // namespace

@interface AhoiDockWorkspaceTarget : NSObject
- (void)openWorkspace:(id)sender;
@end

@implementation AhoiDockWorkspaceTarget

- (void)openWorkspace:(id)sender {
  if (![sender isKindOfClass:NSMenuItem.class]) {
    return;
  }
  NSMenuItem* item = static_cast<NSMenuItem*>(sender);
  const std::vector<ahoi::workspace_window::DockEntry>& entries =
      CurrentEntries();
  if (item.tag < 0 || static_cast<size_t>(item.tag) >= entries.size()) {
    return;
  }
  const ahoi::workspace_window::DockEntry entry =
      entries[static_cast<size_t>(item.tag)];
  if (![item.representedObject isKindOfClass:NSString.class] ||
      base::SysNSStringToUTF8(item.representedObject) !=
          entry.workspace_id.AsLowercaseString()) {
    return;
  }
  // Like Chromium's own Dock items (-[AppController commandFromDock:]).
  [NSApp activateIgnoringOtherApps:YES];
  ahoi::workspace_window::OpenDockEntry(entry);
}

@end

namespace ahoi::workspace_window {
namespace {

AhoiDockWorkspaceTarget* Target() {
  static AhoiDockWorkspaceTarget* __strong target =
      [[AhoiDockWorkspaceTarget alloc] init];
  return target;
}

// The header and one item per entry, in menu order.
NSArray<NSMenuItem*>* SectionItems(const std::vector<DockEntry>& entries) {
  NSMutableArray<NSMenuItem*>* items = [NSMutableArray array];
  // The same word in German and English, as in the Workspace menu.
  NSString* header = @"Workspaces";
  NSMenuItem* title;
  if (@available(macOS 14, *)) {
    title = [NSMenuItem sectionHeaderWithTitle:header];
  } else {
    title = [[NSMenuItem alloc] initWithTitle:header
                                       action:nil
                                keyEquivalent:@""];
    title.enabled = NO;
  }
  title.representedObject = kSectionMarker;
  [items addObject:title];
  for (size_t index = 0; index < entries.size(); ++index) {
    NSMenuItem* item = [[NSMenuItem alloc]
        initWithTitle:base::SysUTF16ToNSString(entries[index].title)
               action:@selector(openWorkspace:)
        keyEquivalent:@""];
    item.target = Target();
    item.tag = static_cast<NSInteger>(index);
    item.representedObject = base::SysUTF8ToNSString(
        entries[index].workspace_id.AsLowercaseString());
    [items addObject:item];
  }
  return items;
}

// AppKit asks the app delegate for its Dock menu only now and then (at launch
// and when a window opens or closes) and the Dock keeps showing that menu in
// between, so a Workspace created meanwhile was missing (#96). AppKit does
// pass on changes to the menu it holds, so this keeps the Workspaces section
// of that menu in step with the switcher: the main Profile's Workspaces and
// the separated Workspaces in local state.
class DockMenuRefresher : public WorkspaceServiceObserver,
                          public ProfileObserver {
 public:
  static DockMenuRefresher& Get() {
    static base::NoDestructor<DockMenuRefresher> refresher;
    return *refresher;
  }

  void Track(NSMenu* menu, Profile* main_profile) {
    menu_ = menu;
    if (main_profile != profile_) {
      StopObservingProfile();
      WorkspaceService* service =
          main_profile ? WorkspaceServiceFactory::GetForProfile(main_profile)
                       : nullptr;
      if (service) {
        profile_ = main_profile;
        profile_observation_.Observe(main_profile);
        workspace_observation_.Observe(service);
      }
    }
    PrefService* local_state =
        g_browser_process ? g_browser_process->local_state() : nullptr;
    if (local_state && local_state_.IsEmpty() &&
        local_state->FindPreference(session::kIsolatedProfilesPref)) {
      local_state_.Init(local_state);
      local_state_.Add(session::kIsolatedProfilesPref,
                       base::BindRepeating(&DockMenuRefresher::Refresh,
                                           base::Unretained(this)));
    }
  }

 private:
  friend class base::NoDestructor<DockMenuRefresher>;
  DockMenuRefresher() = default;
  ~DockMenuRefresher() override = default;

  // WorkspaceServiceObserver:
  void OnWorkspaceListChanged() override { Refresh(); }
  void OnActiveWorkspaceChanged(const base::Uuid&,
                                const std::optional<base::Uuid>&,
                                const std::optional<base::Uuid>&,
                                WorkspaceActivationSource) override {}

  // ProfileObserver: the keyed services go after this notification.
  void OnProfileWillBeDestroyed(Profile*) override { StopObservingProfile(); }

  void StopObservingProfile() {
    workspace_observation_.Reset();
    profile_observation_.Reset();
    profile_ = nullptr;
  }

  // Replaces the section in place. A menu without the section (no Workspace
  // was known when AppKit asked) is left alone: AppKit asks again with the
  // next window.
  void Refresh() {
    NSMenu* menu = menu_;
    if (!menu) {
      return;
    }
    const NSInteger header =
        [menu indexOfItemWithRepresentedObject:kSectionMarker];
    if (header < 0) {
      return;
    }
    std::vector<DockEntry> entries = DockEntries(profile_);
    if (entries.empty()) {
      return;
    }
    while (header + 1 < menu.numberOfItems &&
           [menu itemAtIndex:header + 1].target == Target()) {
      [menu removeItemAtIndex:header + 1];
    }
    [menu removeItemAtIndex:header];
    NSInteger index = header;
    for (NSMenuItem* item in SectionItems(entries)) {
      [menu insertItem:item atIndex:index++];
    }
    CurrentEntries() = std::move(entries);
  }

  NSMenu* __weak menu_ = nil;
  raw_ptr<Profile> profile_ = nullptr;
  base::ScopedObservation<WorkspaceService, WorkspaceServiceObserver>
      workspace_observation_{this};
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  PrefChangeRegistrar local_state_;
};

}  // namespace

bool AddWorkspaceItemsToDockMenu(NSMenu* menu) {
  if (!menu) {
    return false;
  }
  Profile* main_profile = session::GetLoadedMainProfile();
  std::vector<DockEntry> entries = DockEntries(main_profile);
  if (entries.empty()) {
    return false;
  }
  for (NSMenuItem* item in SectionItems(entries)) {
    [menu addItem:item];
  }
  CurrentEntries() = std::move(entries);
  DockMenuRefresher::Get().Track(menu, main_profile);
  return true;
}

}  // namespace ahoi::workspace_window
