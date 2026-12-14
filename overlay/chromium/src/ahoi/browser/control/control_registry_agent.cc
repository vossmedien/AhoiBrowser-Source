// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_registry_agent.h"

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/control/control_registry_resolve.h"
#include "ahoi/browser/control/handlers/console_recorder.h"
#include "ahoi/browser/control/handlers/folder_actions.h"
#include "ahoi/browser/control/handlers/page_actions.h"
#include "ahoi/browser/control/handlers/page_changes.h"
#include "ahoi/browser/control/handlers/page_frames.h"
#include "ahoi/browser/control/handlers/page_input_actions.h"
#include "ahoi/browser/control/handlers/page_pointer_actions.h"
#include "ahoi/browser/control/handlers/page_snapshot.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/functional/bind.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

using DeferredPageTool = void (*)(content::WebContents*,
                                  const ControlParams&,
                                  DeferredCompletion);
using ScopedPageTool = ControlResult (*)(content::WebContents*,
                                         const ControlParams&,
                                         const ScopeSet&);

// The WebContents behind the published `tabId`, exactly as the other page
// adapters resolve it; on failure `*error` holds the answer.
content::WebContents* ResolvePage(Deps deps,
                                  const ControlParams& params,
                                  std::optional<ControlResult>* error) {
  std::string tab_id;
  if (std::optional<ControlResult> failed =
          tab_actions::ReadRequiredString(params, "tabId", &tab_id)) {
    *error = std::move(failed);
    return nullptr;
  }
  tabs::TabInterface* tab = tab_actions::ResolveTab(
      ResolveBridge(deps.profile, deps.session_bridge), tab_id);
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents) {
    *error = ControlResult::Error(
        "not_found", tab ? "the tab has no web contents"
                         : "tabId does not identify an open tab");
  }
  return contents;
}

// Page tools that take an optional `frameId`: the frame must belong to the
// tab, run in its process, and share the top frame's origin unless the token
// may run page scripts (page_frames.h).
void RunFramedTool(DeferredPageTool tool,
                   Deps deps,
                   const ClientContext& context,
                   const ControlParams& params,
                   DeferredCompletion done) {
  std::optional<ControlResult> error;
  content::WebContents* contents = ResolvePage(deps, params, &error);
  if (!contents) {
    std::move(done).Run(std::move(*error));
    return;
  }
  if (std::optional<ControlResult> denied =
          CheckFrameAccess(contents, params, context.scopes)) {
    std::move(done).Run(std::move(*denied));
    return;
  }
  tool(contents, params, std::move(done));
}

// Input tools answer with the P12 change report (page_changes.h).
void RunReportedTool(PageInputTool tool,
                     Deps deps,
                     const ClientContext&,
                     const ControlParams& params,
                     DeferredCompletion done) {
  std::optional<ControlResult> error;
  content::WebContents* contents = ResolvePage(deps, params, &error);
  if (!contents) {
    std::move(done).Run(std::move(*error));
    return;
  }
  RunWithChangeReport(tool, contents, params, std::move(done));
}

// Synchronous page tools whose answer depends on the caller's scopes.
ControlResult RunScopedPageTool(ScopedPageTool tool,
                                Deps deps,
                                const ClientContext& context,
                                const ControlParams& params) {
  std::optional<ControlResult> error;
  content::WebContents* contents = ResolvePage(deps, params, &error);
  if (!contents) {
    return std::move(*error);
  }
  return tool(contents, params, context.scopes);
}

ControlResult RunFolderTool(folder_actions::FolderTool tool,
                            Deps deps,
                            const ClientContext&,
                            const ControlParams& params) {
  return folder_actions::RunOnBridge(
      tool, ResolveBridge(deps.profile, deps.session_bridge), params);
}

MethodSpec Deferred(std::string method,
                    Scope scope,
                    DeferredHandler handler) {
  MethodSpec spec;
  spec.method = std::move(method);
  spec.required_scope = scope;
  spec.mutates_state = false;
  spec.deferred_handler = std::move(handler);
  return spec;
}

MethodSpec Sync(std::string method,
                Scope scope,
                bool mutates_state,
                base::RepeatingCallback<ControlResult(const ClientContext&,
                                                      const ControlParams&)>
                    handler) {
  MethodSpec spec;
  spec.method = std::move(method);
  spec.required_scope = scope;
  spec.mutates_state = mutates_state;
  spec.handler = std::move(handler);
  return spec;
}

}  // namespace

void AppendAgentTools(std::vector<MethodSpec>& methods, Deps deps) {
  // --- reading the page ---------------------------------------------------
  methods.push_back(Deferred(
      "page.snapshot", Scope::kReadContent,
      base::BindRepeating(&RunFramedTool, &Snapshot, deps)));
  methods.push_back(Deferred(
      "page.content", Scope::kReadContent,
      base::BindRepeating(&RunFramedTool, &Content, deps)));
  methods.push_back(Deferred(
      "page.evaluate", Scope::kPageScript,
      base::BindRepeating(&RunFramedTool, &Evaluate, deps)));
  methods.push_back(Sync("page.frames", Scope::kReadContent,
                         /*mutates_state=*/false,
                         base::BindRepeating(&RunScopedPageTool, &ListFrames,
                                             deps)));
  methods.push_back(Sync("page.console", Scope::kReadContent,
                         /*mutates_state=*/false,
                         base::BindRepeating(&RunScopedPageTool, &ReadConsole,
                                             deps)));

  // --- acting on the page, each with its change report ---------------------
  methods.push_back(Deferred(
      "page.click", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Click, deps)));
  methods.push_back(Deferred(
      "page.type", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Type, deps)));
  methods.push_back(Deferred(
      "page.key", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Key, deps)));
  methods.push_back(Deferred(
      "page.hover", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Hover, deps)));
  methods.push_back(Deferred(
      "page.drag", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Drag, deps)));
  methods.push_back(Deferred(
      "page.scroll", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Scroll, deps)));
  methods.push_back(Deferred(
      "page.check", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Check, deps)));
  methods.push_back(Deferred(
      "page.select", Scope::kPageScript,
      base::BindRepeating(&RunReportedTool, &Select, deps)));

  // --- sidebar folders ----------------------------------------------------
  methods.push_back(Sync("folder.create", Scope::kControl,
                         /*mutates_state=*/true,
                         base::BindRepeating(&RunFolderTool,
                                             &folder_actions::Create, deps)));
  methods.push_back(Sync("folder.rename", Scope::kControl,
                         /*mutates_state=*/true,
                         base::BindRepeating(&RunFolderTool,
                                             &folder_actions::Rename, deps)));
  methods.push_back(Sync("folder.move", Scope::kControl,
                         /*mutates_state=*/true,
                         base::BindRepeating(&RunFolderTool,
                                             &folder_actions::Move, deps)));
  methods.push_back(Sync("folder.dissolve", Scope::kControl,
                         /*mutates_state=*/true,
                         base::BindRepeating(&RunFolderTool,
                                             &folder_actions::Dissolve, deps)));
  // Deleting removes saved pages, which is library management.
  methods.push_back(Sync("folder.delete", Scope::kManage,
                         /*mutates_state=*/true,
                         base::BindRepeating(&RunFolderTool,
                                             &folder_actions::Delete, deps)));
}

}  // namespace ahoi::control
