// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEFERRED_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEFERRED_H_

#include "ahoi/browser/control/control_registry_deps.h"
#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

namespace content {
class WebContents;
}  // namespace content

class Profile;

namespace ahoi::control {

// Deferred adapters: the tool answers through `done`, so the server replies from
// the service callback instead of blocking the UI thread.
using PageDeferredTool = void (*)(content::WebContents*,
                                  const ControlParams&,
                                  DeferredCompletion);
using ProfileDeferredTool = void (*)(Profile*,
                                     const ControlParams&,
                                     DeferredCompletion);

void RunPageDeferredTool(PageDeferredTool tool,
                         Deps deps,
                         const ClientContext& context,
                         const ControlParams& params,
                         DeferredCompletion done);

// Profile-plus-optional-tab tools (`devtools.cookies`): the tab is resolved
// here, a missing `tabId` is not an error because the tool then reads the whole
// profile.
using ProfileContentsDeferredTool = void (*)(Profile*,
                                             content::WebContents*,
                                             const ControlParams&,
                                             DeferredCompletion);

void RunProfileContentsDeferredTool(ProfileContentsDeferredTool tool,
                                    Deps deps,
                                    const ClientContext& context,
                                    const ControlParams& params,
                                    DeferredCompletion done);

void RunProfileDeferredTool(ProfileDeferredTool tool,
                            Deps deps,
                            const ClientContext& context,
                            const ControlParams& params,
                            DeferredCompletion done);

// `window.snapshot`: the window is resolved here like for every window tool,
// the picture arrives with the compositor's next frame.
void RunWindowSnapshotTool(Deps deps,
                           const ClientContext& context,
                           const ControlParams& params,
                           DeferredCompletion done);

// The schema's own summary for `privacy.mode`: reading needs the read scope,
// setting needs `control`. One required_scope cannot express that, so the write
// is gated here.
ControlResult RunPrivacyModeTool(Deps deps,
                                 const ClientContext& context,
                                 const ControlParams& params);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEFERRED_H_
