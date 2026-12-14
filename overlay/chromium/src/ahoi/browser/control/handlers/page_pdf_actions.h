// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_PDF_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_PDF_ACTIONS_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "base/functional/callback.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// `page.pdf` of the ACP/1 control surface (AC-34 of
// docs/design/2026-10-29-mcp-control-surface.md): renders the tab through the
// same transient DevTools session the other page tools use
// (`Page.printToPDF`), writes the resulting bytes to `path` and answers with
// that path and the SHA-256 of exactly the bytes that were written.
//
// Params: `path` (string, 1 .. 4096 bytes, absolute, no `..` component).
// Result: `{"path": <string>, "sha256": <64 lowercase hex>}`.
//
// Like `page.screenshot` this runs on http(s) pages only; every other committed
// scheme answers `unsupported`, because the control session must not be able to
// print WebUI or internal pages.
//
// The file write happens on a thread pool worker: Chromium forbids blocking
// file I/O on the UI thread, and a PDF can be several megabytes. `done` still
// runs on the UI sequence and exactly once — with the result, with a protocol
// failure, or with `internal` when the browser is shutting down.
void Pdf(content::WebContents* contents,
         const ControlParams& params,
         DeferredCompletion done);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_PDF_ACTIONS_H_
