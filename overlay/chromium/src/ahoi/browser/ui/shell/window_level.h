// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_H_
#define AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_H_

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "ui/gfx/native_ui_types.h"

namespace views {
class Widget;
}

namespace ahoi::window_level {

// "Immer im Vordergrund" (issue #81, P223): a browser window floats above the
// windows of other applications. The state belongs to the window and lives as
// long as it does; it is the widget's own z-order level, so there is no second
// copy that could drift from what the window server shows.

// True when `widget` is a top-level widget kept above other windows.
bool IsAlwaysOnTop(const views::Widget* widget);
bool IsAlwaysOnTop(gfx::NativeWindow window);

// Sets or clears the state and tells every observer. A null widget, a child
// widget or an unchanged state does nothing.
void SetAlwaysOnTop(views::Widget* widget, bool always_on_top);

// Flips the state of the top-level widget behind `window`. Returns the new
// state; false when `window` has no widget.
bool ToggleAlwaysOnTop(gfx::NativeWindow window);

// Runs `callback` with the widget whose state changed. Main thread only; the
// subscription must not outlive the observer.
base::CallbackListSubscription AddObserver(
    base::RepeatingCallback<void(views::Widget*)> callback);

}  // namespace ahoi::window_level

#endif  // AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_H_
