// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/shell/command_key_reveal_monitor.h"

#import <AppKit/AppKit.h>

#include <cstdint>
#include <ios>
#include <memory>
#include <utility>

#include "ahoi/browser/ui/shell/command_tap_detector.h"
#include "ahoi/browser/ui/shell/navigation_surface_diagnostics.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"

namespace ahoi {

namespace {

constexpr NSEventModifierFlags kOtherModifiers =
    NSEventModifierFlagControl | NSEventModifierFlagOption;

CommandRevealModifiers ToRevealModifiers(NSEventModifierFlags flags) {
  return {
      .command = (flags & NSEventModifierFlagCommand) != 0,
      .shift = (flags & NSEventModifierFlagShift) != 0,
      .other = (flags & kOtherModifiers) != 0,
  };
}

}  // namespace

struct CommandKeyRevealMonitor::Impl {
  ~Impl() {
    if (flags_monitor) {
      [NSEvent removeMonitor:flags_monitor];
    }
    if (input_monitor) {
      [NSEvent removeMonitor:input_monitor];
    }
    if (resign_key_observer) {
      [NSNotificationCenter.defaultCenter removeObserver:resign_key_observer];
    }
    if (become_key_observer) {
      [NSNotificationCenter.defaultCenter removeObserver:become_key_observer];
    }
  }

  // The browser window or one of its child windows (bubbles, the command
  // bar, popups): Command+Shift held over any of them belongs to this window.
  bool BelongsToBrowser(NSWindow* candidate) const {
    NSWindow* const browser = window;
    for (NSWindow* w = candidate; w && browser; w = w.parentWindow) {
      if (w == browser) {
        return true;
      }
    }
    return false;
  }

  void HandleFlagsChanged(NSEventModifierFlags flags) {
    const CommandRevealTransition transition = chord_state.OnModifiersChanged(
        ToRevealModifiers(flags), base::TimeTicks::Now());
    if (transition.tapped) {
      tapped.Run();
    }
    held_changed.Run(transition.held);
  }

  void HandleOtherInput() {
    if (chord_state.OnOtherInput()) {
      held_changed.Run(false);
    }
  }

  // Key status moved to a window outside this browser window (another
  // window, another application): a release there never reaches this
  // monitor, so the press is dropped.
  void FocusLeft() {
    focus_inside = false;
    chord_state.ResetOnFocusLeft();
    held_changed.Run(false);
  }

  // Key status came back from outside: modifiers may have changed meanwhile.
  void FocusEntered() {
    focus_inside = true;
    const bool held = chord_state.ResetOnFocusEntered(
        ToRevealModifiers(NSEvent.modifierFlags));
    held_changed.Run(held);
  }

  void OnResignedKey() {
    // AppKit makes the next window key after this notification; only then
    // is it known whether key status stayed within the browser window.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&Impl::CheckFocusAfterResign,
                                  weak_factory.GetWeakPtr()));
  }

  void CheckFocusAfterResign() {
    if (focus_inside && !BelongsToBrowser(NSApp.keyWindow)) {
      FocusLeft();
    }
  }

  void OnBecameKey(NSWindow* key_window) {
    if (BelongsToBrowser(key_window)) {
      // Moving between the browser window and its own child windows keeps
      // a press or tap that is under way (#122: a key change in the middle
      // of the chord swallowed the tap).
      if (!focus_inside) {
        FocusEntered();
      }
    } else if (focus_inside) {
      FocusLeft();
    }
  }

  NSWindow* __weak window = nil;
  HeldChangedCallback held_changed;
  base::RepeatingClosure tapped;
  CommandRevealChordState chord_state;
  bool focus_inside = false;
  id __strong flags_monitor = nil;
  id __strong input_monitor = nil;
  id __strong resign_key_observer = nil;
  id __strong become_key_observer = nil;
  base::WeakPtrFactory<Impl> weak_factory{this};
};

CommandKeyRevealMonitor::CommandKeyRevealMonitor(
    gfx::NativeWindow window,
    HeldChangedCallback held_changed,
    base::RepeatingClosure tapped)
    : impl_(std::make_unique<Impl>()) {
  NSWindow* ns_window = window.GetNativeNSWindow();
  if (!ns_window) {
    return;
  }
  // Compared by identity, not by window number: a number read before the
  // window is on screen may be invalid and would leave the monitor dead.
  impl_->window = ns_window;
  impl_->held_changed = std::move(held_changed);
  impl_->tapped = std::move(tapped);

  // The monitors and observers are removed in ~Impl, so this pointer
  // outlives their handlers.
  Impl* const impl = impl_.get();
  impl_->flags_monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged
                                   handler:^NSEvent*(NSEvent* event) {
                                     @autoreleasepool {
                                       NSWindow* const target =
                                           event.window ?: NSApp.keyWindow;
                                       const bool mine =
                                           impl->BelongsToBrowser(target);
                                       if (TracesCommandKey()) {
                                         const CommandRevealModifiers mods =
                                             ToRevealModifiers(
                                                 event.modifierFlags);
                                         LOG(WARNING)
                                             << "ahoi-command-key flags="
                                             << (mods.command && mods.shift
                                                     ? "cmd+shift"
                                                 : mods.command ? "cmd"
                                                 : mods.shift   ? "shift"
                                                                : "none")
                                             << " raw=0x" << std::hex
                                             << static_cast<uint64_t>(
                                                    event.modifierFlags)
                                             << std::dec << " key_code="
                                             << event.keyCode
                                             << " event_window="
                                             << event.window.windowNumber
                                             << " key_window="
                                             << NSApp.keyWindow.windowNumber
                                             << " browser_window="
                                             << impl->window.windowNumber
                                             << " mine=" << mine;
                                       }
                                       if (mine) {
                                         impl->HandleFlagsChanged(
                                             event.modifierFlags);
                                       }
                                     }
                                     return event;
                                   }];

  // A key or button used while Command+Shift is down makes it a shortcut or a
  // modified click, wherever that event lands.
  impl_->input_monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:(NSEventMaskKeyDown |
                                            NSEventMaskLeftMouseDown |
                                            NSEventMaskRightMouseDown |
                                            NSEventMaskOtherMouseDown)
                                   handler:^NSEvent*(NSEvent* event) {
                                     impl->HandleOtherInput();
                                     return event;
                                   }];

  // App-switching or system shortcuts (such as Cmd-Shift-4) release modifiers
  // while another window or overlay is active, so this window's local monitor
  // never sees that transition. Dropping the state when key status leaves the
  // window keeps the surface from staying pinned open by a chord that is no
  // longer held. Key status moving to one of the window's own child windows is
  // not leaving it.
  impl_->resign_key_observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSWindowDidResignKeyNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification* notification) {
                if (TracesCommandKey()) {
                  LOG(WARNING) << "ahoi-command-key resign_key="
                               << [notification.object windowNumber];
                }
                // A closing child window may already have left its parent,
                // so while focus is inside any resign gets the check.
                if (impl->focus_inside ||
                    impl->BelongsToBrowser(notification.object)) {
                  impl->OnResignedKey();
                }
              }];

  // The reverse transition also has no flags-changed event: Cmd-Shift-Tab back
  // into the window can leave the chord held while the window becomes key.
  impl_->become_key_observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSWindowDidBecomeKeyNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification* notification) {
                if (TracesCommandKey()) {
                  LOG(WARNING) << "ahoi-command-key become_key="
                               << [notification.object windowNumber];
                }
                impl->OnBecameKey(notification.object);
              }];

  // Attaching to the active window while Command+Shift is already down must
  // reveal immediately, and a reattached view must not inherit a stale lease
  // from before the detach. An inactive window waits for OnBecameKey so a
  // release outside this window cannot leave kCommandHeld stuck.
  impl_->focus_inside = impl_->BelongsToBrowser(NSApp.keyWindow);
  const bool held = impl_->focus_inside
                        ? impl_->chord_state.ResetOnFocusEntered(
                              ToRevealModifiers(NSEvent.modifierFlags))
                        : false;
  impl_->held_changed.Run(held);
}

CommandKeyRevealMonitor::~CommandKeyRevealMonitor() = default;

}  // namespace ahoi
