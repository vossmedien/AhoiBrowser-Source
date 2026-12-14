// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_CHANGES_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_CHANGES_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "base/time/time.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// P12 change report. An input tool (`page.click`, `page.type`, `page.key` and
// the pointer tools) runs between two captures of the page's interactive
// elements; its answer then carries
//   "changes": {"added"?, "removed"?, "changed"?, "more"?, "focus"?}
//                                                              same document
//   "changes": {"navigated": true, "url": <new URL>}           new document
//   "changes": {"available": false}                            not readable
// so an agent learns what its action did without a second snapshot. The
// capture is read-only (Accessibility.getFullAXTree) and the action itself is
// unchanged. `changes: false` in the parameters skips both captures.
using PageInputTool = void (*)(content::WebContents*,
                               const ControlParams&,
                               DeferredCompletion);

// Time the page gets to react before the second capture.
inline constexpr base::TimeDelta kChangeSettleDelay = base::Milliseconds(350);
inline constexpr size_t kMaxChangeEntries = 25;

void RunWithChangeReport(PageInputTool tool,
                         content::WebContents* contents,
                         const ControlParams& params,
                         DeferredCompletion done);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_CHANGES_H_
