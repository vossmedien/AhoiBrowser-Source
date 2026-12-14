// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_PAGE_FIRST_SHORTCUT_GATE_H_
#define AHOI_BROWSER_NAVIGATION_PAGE_FIRST_SHORTCUT_GATE_H_

#include <cstdint>
#include <optional>

#include "base/time/time.h"
#include "ui/base/accelerators/accelerator.h"

namespace ahoi::shortcuts {

// How long a second press of the same Ahoi shortcut still counts as "the page
// kept the first one, run the Ahoi command now". A deliberate double press,
// short enough that using a page's own shortcut twice in a row stays with the
// page.
inline constexpr base::TimeDelta kSecondPressWindow = base::Milliseconds(600);

// Decides, for an Ahoi shortcut pressed while a page has the keyboard focus,
// whether the page or Ahoi gets it. The first press goes to the page. A page
// that does not use the key hands it back and Ahoi runs the command as
// before. A page that keeps the key (preventDefault) hands nothing back; the
// second press of the same key in the same page within `kSecondPressWindow`
// then runs the Ahoi command without asking the page again.
//
// Pure state, one instance per window. The caller supplies the time and an
// opaque token for the page that has the focus; the token is only compared,
// never dereferenced.
class PageFirstShortcutGate {
 public:
  enum class Decision {
    // Forward the key to the page; do not run the Ahoi command now.
    kOfferToPage,
    // Run the Ahoi command now; the page does not see this press.
    kRunCommand,
  };

  PageFirstShortcutGate();
  PageFirstShortcutGate(const PageFirstShortcutGate&) = delete;
  PageFirstShortcutGate& operator=(const PageFirstShortcutGate&) = delete;
  ~PageFirstShortcutGate();

  // A key-down of an Ahoi shortcut is about to reach the page `page_token`.
  // An auto-repeat of a held key is never a second press: it goes to the page
  // and leaves the state alone.
  Decision OnShortcutPressed(uintptr_t page_token,
                             const ui::Accelerator& accelerator,
                             bool is_auto_repeat,
                             base::TimeTicks now);

  // The page handed the key back unused. The caller runs the Ahoi command;
  // the next press is a first press again.
  void OnReturnedUnhandled(uintptr_t page_token,
                           const ui::Accelerator& accelerator);

  // Forget a waiting first press, for example when the focused page changes.
  void Reset();

  bool has_pending_press_for_testing() const { return pending_.has_value(); }

 private:
  struct PendingPress {
    uintptr_t page_token;
    ui::KeyboardCode key_code;
    int modifiers;
    base::TimeTicks pressed_at;
  };

  bool Matches(const PendingPress& pending,
               uintptr_t page_token,
               const ui::Accelerator& accelerator) const;

  std::optional<PendingPress> pending_;
};

}  // namespace ahoi::shortcuts

#endif  // AHOI_BROWSER_NAVIGATION_PAGE_FIRST_SHORTCUT_GATE_H_
