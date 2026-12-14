// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_registry_deferred.h"

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/control/control_registry_resolve.h"
#include "ahoi/browser/control/handlers/page_actions.h"
#include "ahoi/browser/control/handlers/settings_actions.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/control/handlers/window_snapshot.h"
#include "ahoi/browser/session/session_bridge.h"
#include "chrome/browser/profiles/profile.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
void RunPageDeferredTool(PageDeferredTool tool,
                         Deps deps,
                         const ClientContext&,
                         const ControlParams& params,
                         DeferredCompletion done) {
  std::string tab_id;
  if (std::optional<ControlResult> error =
          tab_actions::ReadRequiredString(params, "tabId", &tab_id)) {
    std::move(done).Run(std::move(*error));
    return;
  }
  tabs::TabInterface* tab = tab_actions::ResolveTab(
      ResolveBridge(deps.profile, deps.session_bridge), tab_id);
  if (!tab) {
    std::move(done).Run(ControlResult::Error(
        "not_found", "tabId does not identify an open tab"));
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    std::move(done).Run(
        ControlResult::Error("not_found", "the tab has no web contents"));
    return;
  }
  tool(contents, params, std::move(done));
}

void RunProfileContentsDeferredTool(ProfileContentsDeferredTool tool,
                                    Deps deps,
                                    const ClientContext&,
                                    const ControlParams& params,
                                    DeferredCompletion done) {
  content::WebContents* contents = nullptr;
  if (const std::string* tab_id = params.FindString("tabId")) {
    tabs::TabInterface* tab = tab_actions::ResolveTab(
        ResolveBridge(deps.profile, deps.session_bridge), *tab_id);
    if (!tab) {
      std::move(done).Run(ControlResult::Error(
          "not_found", "tabId does not identify an open tab"));
      return;
    }
    contents = tab->GetContents();
    if (!contents) {
      std::move(done).Run(
          ControlResult::Error("not_found", "the tab has no web contents"));
      return;
    }
  }
  tool(deps.profile, contents, params, std::move(done));
}

void RunProfileDeferredTool(ProfileDeferredTool tool,
                            Deps deps,
                            const ClientContext&,
                            const ControlParams& params,
                            DeferredCompletion done) {
  tool(deps.profile, params, std::move(done));
}

void RunWindowSnapshotTool(Deps deps,
                           const ClientContext& context,
                           const ControlParams& params,
                           DeferredCompletion done) {
  WindowSnapshot(ResolveWindow(deps.profile, deps.browser, params, context),
                 params, std::move(done));
}

ControlResult RunPrivacyModeTool(Deps deps,
                                 const ClientContext& context,
                                 const ControlParams& params) {
  if (params.Find("mode") && !context.scopes.Has(Scope::kControl)) {
    return ControlResult::Error(
        "scope_denied",
        "setting the privacy mode requires the control scope");
  }
  return settings_actions::GetOrSetPrivacyMode(deps.profile, params);
}

}  // namespace ahoi::control
