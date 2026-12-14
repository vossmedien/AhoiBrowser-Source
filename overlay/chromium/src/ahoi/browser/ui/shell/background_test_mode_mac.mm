// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/shell/background_test_mode_mac.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <vector>

#include "ahoi/browser/ui/shell/background_test_mode.h"
#include "base/apple/foundation_util.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/chrome_paths_internal.h"
#include "content/public/common/content_switches.h"

// The mode is built from four parts, all installed once before the first
// window exists:
//   1. the activation policy "accessory", which keeps the instance out of the
//      Dock and the app switcher but, unlike "prohibited", still lets the
//      window server put its windows on screen, so the compositor draws and
//      window.snapshot has a frame to copy;
//   2. replacements for the calls that would activate the application or lift
//      the policy again, because Chromium issues them whenever it shows a
//      window;
//   3. lowered window levels, applied when a window is created and whenever a
//      level is set;
//   4. Chromium's own switch against backgrounding occluded windows, so pages
//      under other applications' windows keep rendering.
// Key and main window state is deliberately left to AppKit: an inactive
// application has no key window, so focus-dependent page behaviour differs
// from a visible run (docs/TESTING.md).
//
// The replacements are category methods exchanged with AppKit's own. After
// the exchange a call to the `ahoiBackgroundTest_` selector runs AppKit's
// implementation.

@interface NSApplication (AhoiBackgroundTestMode)
@end

@implementation NSApplication (AhoiBackgroundTestMode)

- (void)ahoiBackgroundTest_activateIgnoringOtherApps:(BOOL)ignoreOtherApps {
}

- (void)ahoiBackgroundTest_activate {
}

- (BOOL)ahoiBackgroundTest_setActivationPolicy:
    (NSApplicationActivationPolicy)policy {
  return [self ahoiBackgroundTest_setActivationPolicy:
                   NSApplicationActivationPolicyAccessory];
}

// -unhide: restores the windows and activates; the windows are all that a
// test instance may get back.
- (void)ahoiBackgroundTest_unhide:(id)sender {
  [self unhideWithoutActivation];
}

@end

@interface NSRunningApplication (AhoiBackgroundTestMode)
@end

@implementation NSRunningApplication (AhoiBackgroundTestMode)

// Other applications stay activatable; only this process is refused.
- (BOOL)ahoiBackgroundTest_activateWithOptions:
    (NSApplicationActivationOptions)options {
  if (self.processIdentifier == NSProcessInfo.processInfo.processIdentifier) {
    return NO;
  }
  return [self ahoiBackgroundTest_activateWithOptions:options];
}

@end

@interface NSWindow (AhoiBackgroundTestMode)
- (instancetype)
    ahoiBackgroundTest_initWithContentRect:(NSRect)contentRect
                                 styleMask:(NSWindowStyleMask)style
                                   backing:(NSBackingStoreType)backingStoreType
                                     defer:(BOOL)flag
    __attribute__((objc_method_family(init)));
- (instancetype)
    ahoiBackgroundTest_initWithContentRect:(NSRect)contentRect
                                 styleMask:(NSWindowStyleMask)style
                                   backing:(NSBackingStoreType)backingStoreType
                                     defer:(BOOL)flag
                                    screen:(NSScreen*)screen
    __attribute__((objc_method_family(init)));
@end

@implementation NSWindow (AhoiBackgroundTestMode)

- (void)ahoiBackgroundTest_setLevel:(NSWindowLevel)level {
  [self ahoiBackgroundTest_setLevel:ahoi::BackgroundTestWindowLevel(level)];
}

// A window that never receives -setLevel: would stay at the normal level, so
// each one is lowered as soon as it exists. `self.level = self.level` goes
// through the exchanged setter above.
- (instancetype)
    ahoiBackgroundTest_initWithContentRect:(NSRect)contentRect
                                 styleMask:(NSWindowStyleMask)style
                                   backing:(NSBackingStoreType)backingStoreType
                                     defer:(BOOL)flag {
  self = [self ahoiBackgroundTest_initWithContentRect:contentRect
                                            styleMask:style
                                              backing:backingStoreType
                                                defer:flag];
  if (self) {
    self.level = self.level;
  }
  return self;
}

- (instancetype)
    ahoiBackgroundTest_initWithContentRect:(NSRect)contentRect
                                 styleMask:(NSWindowStyleMask)style
                                   backing:(NSBackingStoreType)backingStoreType
                                     defer:(BOOL)flag
                                    screen:(NSScreen*)screen {
  self = [self ahoiBackgroundTest_initWithContentRect:contentRect
                                            styleMask:style
                                              backing:backingStoreType
                                                defer:flag
                                               screen:screen];
  if (self) {
    self.level = self.level;
  }
  return self;
}

@end

// Second line of defence behind the replaced calls: the window server can
// change the activation policy on its own when a window appears, and a path
// that is not replaced could still activate the application. Both are undone
// and logged, so a run that disturbed the user is visible in the log.
@interface AhoiBackgroundTestModeGuard : NSObject
- (void)start;
@end

@implementation AhoiBackgroundTestModeGuard {
  NSRunningApplication* __strong _application;
  id<NSObject> __strong _activity;
}

- (void)start {
  // An application whose windows are all covered is put into App Nap, which
  // throttles the timers a driven test instance depends on.
  _activity = [NSProcessInfo.processInfo
      beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                        reason:@"AhoiBrowser background test mode"];
  [NSNotificationCenter.defaultCenter
      addObserver:self
         selector:@selector(applicationDidBecomeActive:)
             name:NSApplicationDidBecomeActiveNotification
           object:nil];
  _application = NSRunningApplication.currentApplication;
  [_application addObserver:self
                 forKeyPath:@"activationPolicy"
                    options:NSKeyValueObservingOptionNew
                    context:nullptr];
}

- (void)applicationDidBecomeActive:(NSNotification*)notification {
  LOG(ERROR) << "Background test mode: the application became active and is "
                "deactivated again.";
  [NSApp deactivate];
}

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id>*)change
                       context:(void*)context {
  if (NSApp.activationPolicy == NSApplicationActivationPolicyAccessory) {
    return;
  }
  LOG(WARNING) << "Background test mode: the activation policy changed and "
                  "is set back to accessory.";
  // The replaced setter forces "accessory" whatever is passed.
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
}

@end

namespace ahoi {
namespace {

// Exchanges `original` with `replacement` on `cls`. An inherited or missing
// method is left alone: exchanging it would change every sibling class.
bool ExchangeMethods(Class cls, SEL original, SEL replacement) {
  Method original_method = class_getInstanceMethod(cls, original);
  Method replacement_method = class_getInstanceMethod(cls, replacement);
  if (!original_method || !replacement_method ||
      original_method ==
          class_getInstanceMethod(class_getSuperclass(cls), original)) {
    LOG(ERROR) << "Background test mode: " << class_getName(cls)
               << " does not implement " << sel_getName(original)
               << " itself.";
    return false;
  }
  method_exchangeImplementations(original_method, replacement_method);
  return true;
}

// The directories a test instance must never use: the product's default data
// directory and the family of sync acceptance profiles, which carry live sync
// data (ahoi/app/development_acceptance_profile_mac.mm owns that name).
std::vector<base::FilePath> ProtectedDataDirs(
    const base::FilePath& default_data_dir) {
  std::vector<base::FilePath> protected_dirs = {default_data_dir};
  for (NSString* support in NSSearchPathForDirectoriesInDomains(
           NSApplicationSupportDirectory, NSUserDomainMask, YES)) {
    protected_dirs.push_back(base::apple::NSStringToFilePath(support).Append(
        "AhoiBrowser Sync Acceptance"));
  }
  return protected_dirs;
}

// A build bound to a sync acceptance scope only ever opens that scope's
// profiles (ahoi/app/development_acceptance_profile_mac.mm). Those carry live
// sync data, so they are no test data directory.
bool IsSyncAcceptanceBuild() {
  id scope = [NSBundle.mainBundle
      objectForInfoDictionaryKey:@"AHOI_SYNC_ACCEPTANCE_SCOPE_ID"];
  return [scope isKindOfClass:NSString.class] &&
         static_cast<NSString*>(scope).length > 0;
}

bool ExchangeActivationMethods() {
  bool exchanged = true;
  exchanged &= ExchangeMethods(
      NSApplication.class, @selector(activateIgnoringOtherApps:),
      @selector(ahoiBackgroundTest_activateIgnoringOtherApps:));
  exchanged &=
      ExchangeMethods(NSApplication.class, @selector(setActivationPolicy:),
                      @selector(ahoiBackgroundTest_setActivationPolicy:));
  exchanged &= ExchangeMethods(NSApplication.class, @selector(unhide:),
                               @selector(ahoiBackgroundTest_unhide:));
  exchanged &= ExchangeMethods(
      NSRunningApplication.class, @selector(activateWithOptions:),
      @selector(ahoiBackgroundTest_activateWithOptions:));
  // -activate replaced -activateIgnoringOtherApps: in macOS 14.
  if (@available(macOS 14.0, *)) {
    exchanged &= ExchangeMethods(NSApplication.class, @selector(activate),
                                 @selector(ahoiBackgroundTest_activate));
  }
  return exchanged;
}

bool ExchangeWindowLevelMethods() {
  bool exchanged = true;
  exchanged &= ExchangeMethods(NSWindow.class, @selector(setLevel:),
                               @selector(ahoiBackgroundTest_setLevel:));
  exchanged &= ExchangeMethods(
      NSWindow.class,
      @selector(initWithContentRect:styleMask:backing:defer:),
      @selector(ahoiBackgroundTest_initWithContentRect:styleMask:backing:defer:));
  exchanged &= ExchangeMethods(
      NSWindow.class,
      @selector(initWithContentRect:styleMask:backing:defer:screen:),
      @selector(ahoiBackgroundTest_initWithContentRect:styleMask:backing:defer:screen:));
  return exchanged;
}

bool g_background_test_mode_active = false;

}  // namespace

bool IsBackgroundTestModeActive() {
  return g_background_test_mode_active;
}

void InstallBackgroundTestModeIfRequested() {
  static bool evaluated = false;
  if (evaluated) {
    return;
  }
  evaluated = true;

  base::CommandLine* command_line = base::CommandLine::ForCurrentProcess();
  base::FilePath default_data_dir;
  if (!chrome::GetDefaultUserDataDirectory(&default_data_dir)) {
    default_data_dir.clear();
  }
  const BackgroundTestMode mode =
      EvaluateBackgroundTestMode(*command_line, default_data_dir);
  if (mode == BackgroundTestMode::kNotRequested) {
    return;
  }
  if (mode != BackgroundTestMode::kActive) {
    LOG(WARNING) << "--" << kBackgroundTestModeSwitch << " ignored: "
                 << BackgroundTestModeIgnoredReason(mode) << ".";
    return;
  }
  // The switch value passed the lexical rule. What counts is the directory
  // Chromium really uses, which a policy can set instead of the switch, and
  // where that directory lies on disk.
  base::FilePath data_dir;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &data_dir)) {
    data_dir.clear();
  }
  for (const base::FilePath& protected_dir :
       ProtectedDataDirs(default_data_dir)) {
    if (!IsSeparateFromDefaultDataDir(data_dir, protected_dir) ||
        OverlapsOnDisk(data_dir, protected_dir)) {
      LOG(WARNING) << "--" << kBackgroundTestModeSwitch << " ignored: the "
                   << "data directory in use is missing or is, contains or "
                   << "lies inside a protected data directory.";
      return;
    }
  }
  if (IsSyncAcceptanceBuild()) {
    LOG(WARNING) << "--" << kBackgroundTestModeSwitch << " ignored: this "
                 << "build only opens the profiles of its sync acceptance "
                 << "scope.";
    return;
  }

  // The policy goes first and through AppKit's own setter; afterwards the
  // setter is replaced so nothing lifts it again.
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  const bool activation_exchanged = ExchangeActivationMethods();
  const bool levels_exchanged = ExchangeWindowLevelMethods();

  static AhoiBackgroundTestModeGuard* __strong guard = nil;
  guard = [[AhoiBackgroundTestModeGuard alloc] init];
  [guard start];

  command_line->AppendSwitch(
      switches::kDisableBackgroundingOccludedWindowsForTesting);
  g_background_test_mode_active = true;

  LOG(WARNING) << "Background test mode is active"
               << (activation_exchanged && levels_exchanged
                       ? "."
                       : ", but not every AppKit call could be replaced.");
}

}  // namespace ahoi
