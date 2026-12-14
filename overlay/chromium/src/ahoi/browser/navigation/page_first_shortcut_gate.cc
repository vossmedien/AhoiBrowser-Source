// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/page_first_shortcut_gate.h"

#include "ui/events/event_constants.h"

namespace ahoi::shortcuts {

namespace {

// Only the modifiers that make up a binding; repeat and lock flags differ
// between two presses of the same key.
constexpr int kBindingModifiers = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                                  ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;

}  // namespace

PageFirstShortcutGate::PageFirstShortcutGate() = default;
PageFirstShortcutGate::~PageFirstShortcutGate() = default;

PageFirstShortcutGate::Decision PageFirstShortcutGate::OnShortcutPressed(
    uintptr_t page_token,
    const ui::Accelerator& accelerator,
    bool is_auto_repeat,
    base::TimeTicks now) {
  if (is_auto_repeat) {
    return Decision::kOfferToPage;
  }
  if (pending_ && Matches(*pending_, page_token, accelerator) &&
      now >= pending_->pressed_at &&
      now - pending_->pressed_at <= kSecondPressWindow) {
    pending_.reset();
    return Decision::kRunCommand;
  }
  pending_ = PendingPress{
      .page_token = page_token,
      .key_code = accelerator.key_code(),
      .modifiers = accelerator.modifiers() & kBindingModifiers,
      .pressed_at = now,
  };
  return Decision::kOfferToPage;
}

void PageFirstShortcutGate::OnReturnedUnhandled(
    uintptr_t page_token,
    const ui::Accelerator& accelerator) {
  if (pending_ && Matches(*pending_, page_token, accelerator)) {
    pending_.reset();
  }
}

void PageFirstShortcutGate::Reset() {
  pending_.reset();
}

bool PageFirstShortcutGate::Matches(const PendingPress& pending,
                                    uintptr_t page_token,
                                    const ui::Accelerator& accelerator) const {
  return pending.page_token == page_token &&
         pending.key_code == accelerator.key_code() &&
         pending.modifiers == (accelerator.modifiers() & kBindingModifiers);
}

}  // namespace ahoi::shortcuts
