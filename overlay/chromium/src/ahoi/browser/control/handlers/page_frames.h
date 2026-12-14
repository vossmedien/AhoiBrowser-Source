// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_FRAMES_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_FRAMES_H_

#include <optional>
#include <string_view>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "url/origin.h"

namespace content {
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace ahoi::control {

// Z7, C16: work inside subframes.
//
// A frame is named by its DevTools frame id, the same id CDP uses, so the page
// tools pass it straight on. Only frames of the tab's primary page qualify.
//
// Origin rule: a frame whose origin differs from the top frame's is a foreign
// origin. Reading or driving it needs `page_script` in addition to the tool's
// own scope, because content of a foreign origin is exactly what an embedding
// page could not read itself. Frames in another renderer process are not
// reachable through the tab's DevTools session and answer `unsupported`.

// `page.frames` — every frame of the primary page.
// Result: {"frames": [{"frameId", "parentFrameId"?, "url", "origin",
//          "sameOrigin", "outOfProcess"}]}. URLs lose query and fragment
// unless the token may run page scripts.
ControlResult ListFrames(content::WebContents* contents,
                         const ControlParams& params,
                         const ScopeSet& scopes);

// The frame `frame_id` of the primary page, or null.
content::RenderFrameHost* FindFrame(content::WebContents* contents,
                                    std::string_view frame_id);

// The pure origin rule, separate so it is testable: nullopt when the call may
// proceed, otherwise the error (`scope_denied`).
std::optional<ControlResult> CheckFrameOrigin(const url::Origin& top,
                                              const url::Origin& frame,
                                              const ScopeSet& scopes);

// Applies the rules to a call's optional `frameId`. Returns nullopt when the
// call may proceed (no frame, or an allowed one), else the error to answer.
std::optional<ControlResult> CheckFrameAccess(content::WebContents* contents,
                                              const ControlParams& params,
                                              const ScopeSet& scopes);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_FRAMES_H_
