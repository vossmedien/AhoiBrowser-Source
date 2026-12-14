// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_SNAPSHOT_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_SNAPSHOT_H_

#include <optional>
#include <string>

#include "ahoi/browser/control/control_types.h"
#include "base/functional/callback.h"

class BrowserWindowInterface;
class SkBitmap;

namespace ahoi::control {

// The same type as the server's DeferredCompletion, spelled here so the handler
// layer does not include the server.
using WindowSnapshotCallback = base::OnceCallback<void(ControlResult)>;

// `window.snapshot`: PNG of a whole window as the browser composites it, the
// window's own Views tree together with the page content, as base64 plus the
// raster's dimensions.
//
// The picture is a copy of the window compositor's output inside the browser
// process. It never asks the window server for pixels, so it needs no
// screen-recording permission and does not depend on what is on the screen:
// a window that lies under other windows, as every window of a background test
// instance does (`--ahoi-background-test-mode`, docs/TESTING.md), is captured
// in full. `app.screenshot` stays the synchronous picture of the Views tree
// alone and `page.screenshot` the picture of one page.
//
// Params: `windowId` (optional, resolved by the registry) and `format`
// (`"png"` only, the default).
// Result: `{"windowId", "dataBase64", "width", "height"}`, on macOS also
// `"nativeMaterial": "omitted"` (#93): AppKit's material below the compositor
// (the glass backdrop of the window and the docked sidebar) is not in the
// picture, those areas show only the veil Views paints over it. The raster is
// in logical points on a display with a whole-number scale factor, so a pixel
// in the picture is a point of `window.list`'s geometry.
//
// A hidden or minimised window draws no frames, and neither does a window on
// another Space once Chromium has made its compositor invisible; both are
// answered with `conflict` at once. A frame that does
// not arrive within the budget is `job_failed`, never a silent fallback to the
// Views-only picture. `done` runs exactly once on the calling sequence.
void WindowSnapshot(BrowserWindowInterface* browser,
                    const ControlParams& params,
                    WindowSnapshotCallback done);

// The parameter check of `window.snapshot`. Returns the error, or nullopt when
// the parameters are acceptable. Pure, exposed for the unit test.
std::optional<ControlResult> ValidateWindowSnapshotParams(
    const ControlParams& params);

// Encodes a captured raster into the tool's result, or the error that explains
// why there is none (no pixels, encoding failed, larger than the protocol can
// carry). Pure and thread-agnostic, so the encoding runs off the UI thread and
// the unit test needs no window.
ControlResult BuildWindowSnapshotResult(std::string window_id,
                                        const SkBitmap& bitmap);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_SNAPSHOT_H_
