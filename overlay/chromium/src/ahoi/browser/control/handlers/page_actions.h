// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_ACTIONS_H_

#include <optional>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/control/handlers/page_session.h"
#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/time/time.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// WP-07 of docs/design/2026-10-29-mcp-control-surface.md: the `page.*` tools of
// the ACP/1 control surface (AC-31 … AC-34) as UI-free free functions.
//
// `page.click`, `page.type`, `page.key` and `page.pdf` are deliberately not
// implemented here. No existing Ahoi abstraction injects input events, CDP
// `Input.*` needs viewport coordinate, scroll and focus handling that cannot be
// verified without a built candidate, and none of those tools is described in
// schemas/control-tools.json yet. The registry answers them with `unsupported`
// until a dedicated package owns that path and its browser test.
//
// The page tools work on web content only. Each call opens one transient
// DevTools session for the given tab (the same channel the developer toolkit
// uses), runs its protocol commands and detaches again; no renderer path, V8
// instance or idle observer is created here. Pages whose committed URL is not
// http(s) are rejected with `unsupported` because the session must not be able
// to script WebUI or internal pages.
//
// Every call answers through `done` on the UI sequence: with the DevTools
// answer, with the budget timeout, or when the target closes. Nothing blocks the
// UI thread, which Chromium forbids, so a slow renderer delays only its own
// call. `done` runs exactly once.
//
// All functions are pure: they hold no state between calls, so two calls never
// share a session, a command id or a result.

struct PixelSize {
  int width = 0;
  int height = 0;
};

// `page.evaluate` — runs `expression` in the tab's main world.
// Params: `expression` (1 .. 1048576 bytes, required), `awaitPromise`
// (bool, default true).
// Result: `{"value": <JSON value>}`; `undefined`, functions and symbols become
// `null`, non-JSON numbers arrive as their `unserializableValue` string.
void Evaluate(content::WebContents* contents,
              const ControlParams& params,
              DeferredCompletion done);

// `page.screenshot` — PNG of the viewport or of the whole page.
// Params: `fullPage` (bool, default false), `format` (`"png"` only, default).
// Result: `{"dataBase64": <string>, "width": <int>, "height": <int>}`.
void Screenshot(content::WebContents* contents,
                const ControlParams& params,
                DeferredCompletion done);

// `page.content` — the rendered document.
// Params: `format` (`"html"` or `"text"`, default `"html"`).
// Result: `{"format": <string>, "content": <string>}`.
void Content(content::WebContents* contents,
             const ControlParams& params,
             DeferredCompletion done);

// `page.wait_for` — waits until the page matches, then reports the outcome.
// Params: exactly one of `selector`, `text` or `urlPattern` (string, 1 .. 2048
// bytes; `urlPattern` treats `*` as a wildcard and is otherwise a substring
// test) plus `timeoutMs` (int, 0 .. 60000, default 5000).
// Result: `{"matched": <bool>}`. The call returns within `timeoutMs`; an
// unmatched or unresponsive page yields `matched: false`, never a hang.
void WaitFor(content::WebContents* contents,
             const ControlParams& params,
             DeferredCompletion done);

// One asynchronous wait probe: answers once within `budget` with the outcome of
// a `Runtime.evaluate` that yields a boolean.
using WaitProbe = base::RepeatingCallback<void(
    base::TimeDelta budget,
    base::OnceCallback<void(PageSession::Outcome)> answer)>;

// The loop behind `page.wait_for`, separate so a test can answer the probes.
// `probe` runs until it reports true or `deadline` passes, one at a time, and is
// destroyed once `done` has run. It owns the DevTools session in production.
void RunWaitLoop(WaitProbe probe,
                 base::TimeTicks deadline,
                 DeferredCompletion done);

// Reads width and height from a PNG's IHDR chunk. Returns `std::nullopt` for
// data that is not a PNG or is shorter than its header. Used for the screenshot
// result and covered directly by the unit test.
std::optional<PixelSize> ReadPngSize(base::span<const uint8_t> bytes);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_ACTIONS_H_
