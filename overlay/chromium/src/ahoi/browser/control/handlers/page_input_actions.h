// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_ACTIONS_H_

#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// The input tools of the ACP/1 control surface (`page.click`, `page.type`,
// `page.key`). They deliver real renderer input through the same transient
// DevTools session as the other page tools, so a click, a typed text or a key
// press is produced by the browser's own input pipeline exactly once.
//
// The CDP `Input.*` domain addresses the inspected renderer only: nothing here
// reaches browser chrome, another tab or a native dialog. Every command is
// dispatched at main-frame viewport coordinates or into the page's focused
// element, and each call answers through `done` on the UI sequence, so a slow
// renderer delays only its own call. `done` runs exactly once.
//
// The registry wraps all three in the change report (`page_changes`), which
// adds `changes` to the result unless the call sets `changes: false`.
//
// All three are pure: they hold no state between calls, so two calls never
// share a session, a command id or a result. Pages whose committed URL is not
// http(s) are rejected with `unsupported`, exactly like the read tools, because
// the session must not be able to drive WebUI or internal pages.

// `page.click` — presses and releases a mouse button at the target.
// Params: exactly one of `ref` (`e<n>` from `page.snapshot`), `selector`
// (string, 1 .. 2048 bytes), `text` (string, 1 .. 2048 bytes, the innermost
// visible element containing it) or `x` + `y` (finite viewport CSS pixels, both
// required together); `button` (`"left"`,
// `"right"` or `"middle"`, default `"left"`); `clickCount` (int, 1 .. 3,
// default 1 — the number of press/release pairs the renderer counts as a
// double or triple click).
// Result: `{"ok": true}`.
void Click(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done);

// `page.type` — inserts `text` into the focused element.
// Params: `text` (string, up to 1048576 bytes, may be empty), `selector`
// (string, 1 .. 2048 bytes; focuses that element first) or `ref` (`e<n>`, the
// same; not both), `clear` (bool,
// default false; selects the current content so the insert replaces it).
// Result: `{"ok": true}`.
void Type(content::WebContents* contents,
          const ControlParams& params,
          DeferredCompletion done);

// `page.key` — one key press and release with optional modifiers.
// Params: `key` (1 .. 64 bytes: a single character, or one of the named keys
// Enter, Tab, Escape, Backspace, Delete, Insert, Home, End, PageUp, PageDown,
// ArrowUp/ArrowDown/ArrowLeft/ArrowRight, Space, F1 .. F12), `modifiers`
// (array of `"alt"`, `"ctrl"`, `"meta"` (= Command on macOS) and `"shift"`),
// `ref` (`e<n>`; focuses that element first).
// Result: `{"ok": true}`.
void Key(content::WebContents* contents,
         const ControlParams& params,
         DeferredCompletion done);

// One resolved key press.
struct KeyStroke {
  std::string key;            // DOM `KeyboardEvent.key`
  std::string code;           // DOM `KeyboardEvent.code`; empty without US key
  int virtual_key_code = 0;   // Blink derives `keyCode` from this
  std::string text;           // what `keyDown` types; empty for edit/move keys
  bool needs_shift = false;   // the character only exists with Shift held
};

// Maps a schema `key` to DOM key, code and virtual key code; nullopt means
// `invalid_params` rather than a silent text insertion. Every printable ASCII
// character resolves to itself; `shift` turns `a` into `A` and `1` into `!`. In
// a `shortcut` a letter names its key, so Cmd+A stays the A key without Shift.
std::optional<KeyStroke> ResolveKey(std::string_view key,
                                    bool shift,
                                    bool shortcut = false);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_ACTIONS_H_
