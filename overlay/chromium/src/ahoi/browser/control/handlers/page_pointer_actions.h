// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_POINTER_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_POINTER_ACTIONS_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// Z7, C48 and C18: pointer tools and form state. They use the same transient
// DevTools session and the same `Input.dispatchMouseEvent` path as
// `page.click`, so they reach only the inspected page. Targets are references
// from `page.snapshot` (`ref`, `fromRef`, `toRef`) or main-frame viewport
// points (`x`/`y`, `fromX`/`fromY`, `toX`/`toY`). All answer through `done`
// exactly once and keep no state between calls; the registry wraps them in
// the P12 change report.

// `page.hover` — moves the pointer onto the target.
// Params: `ref` or `x` + `y`. Result: {"ok": true}.
void Hover(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done);

// `page.drag` — presses on the source, moves in steps and releases on the
// destination. Pointer drags only: a source that would start a native
// drag-and-drop session (draggable elements, links, images) is refused with
// `unsupported`, because a system drag loop cannot be driven from here.
// Params: `fromRef` or `fromX` + `fromY`; `toRef` or `toX` + `toY`;
// `steps` (1 .. 50, default 10). Result: {"ok": true}.
void Drag(content::WebContents* contents,
          const ControlParams& params,
          DeferredCompletion done);

// `page.scroll` — `ref` alone scrolls that element into view; `deltaX` /
// `deltaY` (CSS pixels, |d| <= 100000) turn the wheel over `ref`, over `x` +
// `y`, or over the viewport centre. Result: {"ok": true}.
void Scroll(content::WebContents* contents,
            const ControlParams& params,
            DeferredCompletion done);

// `page.check` — sets a checkbox, radio button or switch to `checked`
// (default true) by clicking it when its state differs.
// Params: `ref`, `checked`. Result: {"ok": true, "changed": <bool>}.
void Check(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done);

// `page.select` — picks one option of a <select> by `value`, `label` or
// `index` and fires `input` and `change`.
// Params: `ref` plus exactly one of them. Result: {"ok": true, "value"}.
void Select(content::WebContents* contents,
            const ControlParams& params,
            DeferredCompletion done);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_POINTER_ACTIONS_H_
