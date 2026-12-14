// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_registry.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_registry_agent.h"
#include "ahoi/browser/control/control_registry_deferred.h"
#include "ahoi/browser/control/control_registry_events.h"
#include "ahoi/browser/control/control_registry_resolve.h"
#include "ahoi/browser/control/control_registry_deps.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/control/handlers/cookie_actions.h"
#include "ahoi/browser/control/handlers/devtools_actions.h"
#include "ahoi/browser/control/handlers/extension_actions.h"
#include "ahoi/browser/control/handlers/library_actions.h"
#include "ahoi/browser/control/handlers/page_actions.h"
#include "ahoi/browser/control/handlers/page_pdf_actions.h"
#include "ahoi/browser/control/handlers/read_actions.h"
#include "ahoi/browser/control/handlers/session_actions.h"
#include "ahoi/browser/control/handlers/settings_actions.h"
#include "ahoi/browser/control/handlers/split_actions.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/control/handlers/window_actions.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

// The callback type MethodSpec declares. Handlers are built with
// base::BindRepeating(): a RepeatingCallback has no implicit conversion from a
// functor, and ControlResult is move-only, so every entry binds a stateless
// adapter plus the dependencies it needs.
using Handler = base::RepeatingCallback<ControlResult(const ClientContext&,
                                                      const ControlParams&)>;

// Everything a handler needs, bound into its callback. Every member is
// non-owning: the profile outlives the table, and the optional hints are either
// null or must outlive it.

MethodSpec MakeDeferredSpec(std::string method,
                            std::optional<Scope> scope,
                            bool mutates_state,
                            DeferredHandler handler) {
  MethodSpec spec;
  spec.method = std::move(method);
  spec.required_scope = scope;
  spec.mutates_state = mutates_state;
  spec.deferred_handler = std::move(handler);
  return spec;
}

MethodSpec MakeSpec(std::string method,
                    std::optional<Scope> scope,
                    bool mutates_state,
                    Handler handler) {
  MethodSpec spec;
  spec.method = std::move(method);
  spec.required_scope = scope;
  spec.mutates_state = mutates_state;
  spec.handler = std::move(handler);
  return spec;
}

// A tool that reads without `write_argument` and writes with it.
MethodSpec MakeReadWriteSpec(std::string method,
                             std::optional<Scope> scope,
                             std::string write_argument,
                             Handler handler) {
  MethodSpec spec = MakeSpec(std::move(method), scope, /*mutates_state=*/true,
                             std::move(handler));
  spec.mutating_param = std::move(write_argument);
  return spec;
}

// `tab.list` publishes every tab of the window; its optional `workspaceId`
// filter belongs to the server side, because the handler signature carries no
// parameters. Entries without a workspace binding never match a filter.
void FilterTabsByWorkspace(const ControlParams& params, ControlResult& result) {
  const std::string* workspace_id = params.FindString("workspaceId");
  if (!result.ok || !workspace_id) {
    return;
  }
  base::ListValue* tabs = result.value.FindList("tabs");
  if (!tabs) {
    return;
  }
  base::ListValue kept;
  for (base::Value& entry : *tabs) {
    const base::DictValue* tab = entry.GetIfDict();
    const std::string* tab_workspace =
        tab ? tab->FindString("workspaceId") : nullptr;
    if (!tab_workspace || *tab_workspace != *workspace_id) {
      continue;
    }
    kept.Append(std::move(entry));
  }
  *tabs = std::move(kept);
}

// AC-07: a token without `read_private` never sees an incognito window, even
// though `window.list` reports them.
void DropPrivateWindows(const ClientContext& context, ControlResult& result) {
  if (!result.ok || context.scopes.Has(Scope::kReadPrivate)) {
    return;
  }
  base::ListValue* windows = result.value.FindList("windows");
  if (!windows) {
    return;
  }
  base::ListValue kept;
  for (base::Value& entry : *windows) {
    const base::DictValue* window = entry.GetIfDict();
    if (window && window->FindBool("isPrivate").value_or(false)) {
      continue;
    }
    kept.Append(std::move(entry));
  }
  *windows = std::move(kept);
}

// --- Adapters -------------------------------------------------------------
// One per handler shape. Each is stateless; the dependencies arrive as bound
// arguments, which is what base::BindRepeating() requires.

using ProfileTool = ControlResult (*)(Profile*, const ControlParams&);
using BridgeTool = ControlResult (*)(SessionBridge*, const ControlParams&);
using CompletionTool = ControlResult (*)(SessionBridge*,
                                         const ControlParams&,
                                         tab_actions::Completion);
using PageTool = ControlResult (*)(content::WebContents*, const ControlParams&);
using ProfileContentsTool = ControlResult (*)(Profile*,
                                              content::WebContents*,
                                              const ControlParams&);

ControlResult RunProfileTool(ProfileTool tool,
                             Deps deps,
                             const ClientContext&,
                             const ControlParams& params) {
  return tool(deps.profile, params);
}

ControlResult RunBridgeTool(BridgeTool tool,
                            Deps deps,
                            const ClientContext&,
                            const ControlParams& params) {
  return tool(ResolveBridge(deps.profile, deps.session_bridge), params);
}

ControlResult RunProfileNoParamsTool(ControlResult (*tool)(Profile*),
                                     Deps deps,
                                     const ClientContext&,
                                     const ControlParams&) {
  return tool(deps.profile);
}

// Runs one `page.*` tool on the WebContents behind the published `tabId`, so
// the page tools accept exactly the ids `tab.list` produces.
ControlResult RunPageTool(PageTool tool,
                          Deps deps,
                          const ClientContext&,
                          const ControlParams& params) {
  std::string tab_id;
  if (std::optional<ControlResult> error =
          tab_actions::ReadRequiredString(params, "tabId", &tab_id)) {
    return std::move(*error);
  }
  tabs::TabInterface* tab = tab_actions::ResolveTab(
      ResolveBridge(deps.profile, deps.session_bridge), tab_id);
  if (!tab) {
    return ControlResult::Error("not_found",
                                "tabId does not identify an open tab");
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return ControlResult::Error("not_found", "the tab has no web contents");
  }
  return tool(contents, params);
}

// Tab-addressed tools whose tab is optional: `devtools.header_rules` and
// `devtools.cookies` read every stored origin when no `tabId` is given, so a
// missing tab is not an error there.
ControlResult RunProfileContentsTool(ProfileContentsTool tool,
                                     Deps deps,
                                     const ClientContext&,
                                     const ControlParams& params) {
  content::WebContents* contents = nullptr;
  if (const std::string* tab_id = params.FindString("tabId")) {
    tabs::TabInterface* tab = tab_actions::ResolveTab(
        ResolveBridge(deps.profile, deps.session_bridge), *tab_id);
    if (!tab) {
      return ControlResult::Error("not_found",
                                  "tabId does not identify an open tab");
    }
    contents = tab->GetContents();
    if (!contents) {
      return ControlResult::Error("not_found", "the tab has no web contents");
    }
  }
  return tool(deps.profile, contents, params);
}

ControlResult RunAppInfoTool(Deps deps,
                             const ClientContext&,
                             const ControlParams&) {
  ControlResult result = AppInfo(deps.profile);
  // Revision and connection count are server state; the handler only fills the
  // documented placeholders.
  if (result.ok && deps.server) {
    result.value.Set("revision", deps.server->revision());
    result.value.Set("connectedClients", deps.server->connected_client_count());
  }
  return result;
}

ControlResult RunSyncStatusTool(Deps deps,
                                const ClientContext&,
                                const ControlParams& params) {
  ControlResult result = session_actions::SyncStatus(deps.profile, params);
  // The schema requires the state revision; it is server state, so the handler
  // does not read it.
  if (result.ok && deps.server) {
    result.value.Set("revision", deps.server->revision());
  }
  return result;
}

ControlResult RunWindowListTool(Deps,
                                const ClientContext& context,
                                const ControlParams&) {
  ControlResult result = WindowList();
  DropPrivateWindows(context, result);
  return result;
}

// Window and app lifecycle: the registry only resolves the window, the handler
// drives the same primitive the UI drives.
ControlResult RunAppActivateTool(Deps, const ClientContext&, const ControlParams&) {
  return window_actions::ActivateApp();
}
ControlResult RunAppQuitTool(Deps, const ClientContext&, const ControlParams& params) {
  return window_actions::QuitApp(params);
}

ControlResult RunWindowCreateTool(Deps deps, const ClientContext&, const ControlParams& params) {
  return window_actions::CreateWindow(
      deps.profile, ResolveBridge(deps.profile, deps.session_bridge),
      ResolveWorkspaceService(deps.profile, deps.workspace_service), params);
}
ControlResult RunWindowCloseTool(Deps deps, const ClientContext& context, const ControlParams& params) {
  return window_actions::CloseWindow(
      ResolveWindow(deps.profile, deps.browser, params, context), params);
}
ControlResult RunWindowFocusTool(Deps deps, const ClientContext& context, const ControlParams& params) {
  return window_actions::FocusWindow(
      ResolveWindow(deps.profile, deps.browser, params, context), params);
}
ControlResult RunWindowSetBoundsTool(Deps deps, const ClientContext& context, const ControlParams& params) {
  return window_actions::SetWindowBounds(
      ResolveWindow(deps.profile, deps.browser, params, context), params);
}
ControlResult RunTabStopTool(Deps deps, const ClientContext&, const ControlParams& params) {
  return window_actions::StopTab(
      ResolveBridge(deps.profile, deps.session_bridge), params);
}

ControlResult RunAppScreenshotTool(Deps deps,
                                   const ClientContext& context,
                                   const ControlParams& params) {
  return AppScreenshot(ResolveWindow(deps.profile, deps.browser, params, context),
                       params);
}

ControlResult RunWorkspaceListTool(Deps deps,
                                   const ClientContext& context,
                                   const ControlParams& params) {
  return WorkspaceList(ResolveBridge(deps.profile, deps.session_bridge),
                       ResolveWindow(deps.profile, deps.browser, params, context));
}

ControlResult RunTabListTool(Deps deps,
                             const ClientContext& context,
                             const ControlParams& params) {
  BrowserWindowInterface* window =
      ResolveWindow(deps.profile, deps.browser, params, context);
  ControlResult result =
      TabList(window ? window->GetTabStripModel() : nullptr,
              ResolveBridge(deps.profile, deps.session_bridge), window);
  FilterTabsByWorkspace(params, result);
  return result;
}

ControlResult RunTreeSnapshotTool(Deps deps,
                                  const ClientContext& context,
                                  const ControlParams& params) {
  return TreeSnapshot(ResolveBridge(deps.profile, deps.session_bridge),
                      ResolveWindow(deps.profile, deps.browser, params, context));
}

ControlResult RunTabOpenTool(Deps deps,
                             const ClientContext& context,
                             const ControlParams& params) {
  return tab_actions::Open(
      ResolveWindow(deps.profile, deps.browser, params, context),
      ResolveBridge(deps.profile, deps.session_bridge),
      ResolveWorkspaceService(deps.profile, deps.workspace_service), params);
}

// `tab.archive` and `tab.restore` answer only after the bridge committed: the
// optimistic id in the immediate result is not yet a usable archive entry, so a
// client that restores right away used to get `not_found`. The shared holder
// keeps the completion exactly-once on both the async and the error path.
void RunTabArchiveDeferredTool(Deps deps,
                               const ClientContext& context,
                               const ControlParams& params,
                               DeferredCompletion done) {
  auto completion = std::make_shared<DeferredCompletion>(std::move(done));
  ControlResult immediate = tab_actions::Archive(
      ResolveWindow(deps.profile, deps.browser, params, context),
      ResolveBridge(deps.profile, deps.session_bridge), params,
      base::BindOnce(
          [](std::shared_ptr<DeferredCompletion> completion,
             ControlResult result) {
            DeferredCompletion finish = std::move(*completion);
            if (finish) {
              std::move(finish).Run(std::move(result));
            }
          },
          completion));
  if (!immediate.ok) {
    DeferredCompletion finish = std::move(*completion);
    if (finish) {
      std::move(finish).Run(std::move(immediate));
    }
  }
}

void RunTabCompletionDeferredTool(CompletionTool tool,
                                  Deps deps,
                                  const ClientContext&,
                                  const ControlParams& params,
                                  DeferredCompletion done) {
  auto completion = std::make_shared<DeferredCompletion>(std::move(done));
  ControlResult immediate =
      tool(ResolveBridge(deps.profile, deps.session_bridge), params,
           base::BindOnce(
               [](std::shared_ptr<DeferredCompletion> completion,
                  ControlResult result) {
                 DeferredCompletion finish = std::move(*completion);
                 if (finish) {
                   std::move(finish).Run(std::move(result));
                 }
               },
               completion));
  if (!immediate.ok) {
    DeferredCompletion finish = std::move(*completion);
    if (finish) {
      std::move(finish).Run(std::move(immediate));
    }
  }
}

ControlResult RunWorkspaceRenameTool(Deps deps,
                                     const ClientContext&,
                                     const ControlParams& params) {
  return tab_actions::RenameWorkspace(
      ResolveBridge(deps.profile, deps.session_bridge),
      ResolveWorkspaceService(deps.profile, deps.workspace_service), params);
}

ControlResult RunWorkspaceDeleteTool(Deps deps,
                                     const ClientContext&,
                                     const ControlParams& params) {
  return tab_actions::DeleteWorkspace(
      ResolveBridge(deps.profile, deps.session_bridge),
      ResolveWorkspaceService(deps.profile, deps.workspace_service), params,
      tab_actions::Completion());
}

ControlResult RunWorkspaceActivateTool(Deps deps,
                                       const ClientContext& context,
                                       const ControlParams& params) {
  return tab_actions::ActivateWorkspace(
      ResolveWindow(deps.profile, deps.browser, params, context),
      ResolveBridge(deps.profile, deps.session_bridge),
      ResolveWorkspaceService(deps.profile, deps.workspace_service), params);
}

// split_actions owns the per-method entry point; the method name is the bound
// argument, so one adapter serves all six published tools.
ControlResult RunSplitTool(std::string method,
                           Deps deps,
                           const ClientContext&,
                           const ControlParams& params) {
  return RunSplitMethod(
      method, ResolveBridge(deps.profile, deps.session_bridge), params);
}

// `extension.enable` and `extension.disable` publish only `extensionId`, while
// the shared handler takes the target state as `enabled`. Supplying it here
// keeps one implementation for both published method names.
ControlResult RunExtensionEnabledTool(bool enabled,
                                      Deps deps,
                                      const ClientContext&,
                                      const ControlParams& params) {
  ControlParams with_state = params.Clone();
  with_state.Set("enabled", enabled);
  return SetEnabled(deps.profile, with_state);
}

}  // namespace

std::vector<MethodSpec> BuildMethodTable(Profile* profile,
                                         BrowserWindowInterface* browser,
                                         SessionBridge* session_bridge,
                                         WorkspaceService* workspace_service,
                                         ControlServer* server) {
  const Deps deps{profile, browser, session_bridge, workspace_service, server};

  std::vector<MethodSpec> methods;
  // One entry per published tool except `session.hello`.
  methods.reserve(100);

  // --- app / window (read) -------------------------------------------------
  methods.push_back(MakeSpec("app.info", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunAppInfoTool, deps)));
  methods.push_back(MakeSpec("app.screenshot", Scope::kReadContent,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunAppScreenshotTool, deps)));
  methods.push_back(MakeSpec("window.list", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunWindowListTool, deps)));
  methods.push_back(
      MakeDeferredSpec("window.snapshot", Scope::kReadContent,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunWindowSnapshotTool, deps)));
  methods.push_back(MakeSpec("workspace.list", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunWorkspaceListTool, deps)));
  methods.push_back(MakeSpec("tab.list", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunTabListTool, deps)));
  methods.push_back(MakeSpec("tree.snapshot", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunTreeSnapshotTool, deps)));

  // --- page (P0) -----------------------------------------------------------
  methods.push_back(
      MakeDeferredSpec("page.screenshot", Scope::kReadContent,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunPageDeferredTool, &Screenshot,
                                           deps)));

  // --- app / window (mutations) -------------------------------------------
  methods.push_back(
      MakeSpec("app.activate", Scope::kAdmin, /*mutates_state=*/true,
               base::BindRepeating(&RunAppActivateTool, deps)));
  methods.push_back(MakeSpec("app.quit", Scope::kAdmin, /*mutates_state=*/true,
                             base::BindRepeating(&RunAppQuitTool, deps)));
  methods.push_back(
      MakeSpec("window.create", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWindowCreateTool, deps)));
  methods.push_back(
      MakeSpec("window.close", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWindowCloseTool, deps)));
  methods.push_back(
      MakeSpec("window.focus", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWindowFocusTool, deps)));
  methods.push_back(
      MakeSpec("window.set_bounds", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWindowSetBoundsTool, deps)));

  // --- workspace ----------------------------------------------------------
  methods.push_back(
      MakeSpec("workspace.create", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool,
                                   &tab_actions::CreateWorkspace, deps)));
  methods.push_back(
      MakeSpec("workspace.rename", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWorkspaceRenameTool, deps)));
  methods.push_back(
      MakeSpec("workspace.delete", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunWorkspaceDeleteTool, deps)));
  methods.push_back(
      MakeSpec("workspace.activate", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunWorkspaceActivateTool, deps)));
  methods.push_back(
      MakeDeferredSpec("workspace.export", Scope::kManage,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunProfileDeferredTool,
                                           &session_actions::ExportWorkspace,
                                           deps)));
  methods.push_back(
      MakeDeferredSpec("workspace.import", Scope::kManage,
                       /*mutates_state=*/true,
                       base::BindRepeating(&RunProfileDeferredTool,
                                           &session_actions::ImportWorkspace,
                                           deps)));

  // --- tab ----------------------------------------------------------------
  methods.push_back(MakeSpec("tab.open", Scope::kControl,
                             /*mutates_state=*/true,
                             base::BindRepeating(&RunTabOpenTool, deps)));
  methods.push_back(
      MakeSpec("tab.close", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Close, deps)));
  methods.push_back(MakeSpec(
      "tab.activate", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunBridgeTool, &tab_actions::Activate, deps)));
  methods.push_back(
      MakeSpec("tab.move", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Move, deps)));
  methods.push_back(
      MakeSpec("tab.save", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Save, deps)));
  methods.push_back(MakeDeferredSpec(
      "tab.archive", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunTabArchiveDeferredTool, deps)));
  methods.push_back(MakeDeferredSpec(
      "tab.restore", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunTabCompletionDeferredTool, &tab_actions::Restore,
                          deps)));
  methods.push_back(
      MakeSpec("tab.sleep", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Sleep, deps)));
  methods.push_back(
      MakeSpec("tab.wake", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Wake, deps)));
  methods.push_back(MakeSpec(
      "tab.duplicate", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunBridgeTool, &tab_actions::Duplicate, deps)));
  methods.push_back(MakeDeferredSpec(
      "tab.navigate", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunTabCompletionDeferredTool, &tab_actions::Navigate,
                          deps)));
  methods.push_back(MakeSpec(
      "tab.reload", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunBridgeTool, &tab_actions::Reload, deps)));
  methods.push_back(MakeSpec("tab.stop", Scope::kControl,
                             /*mutates_state=*/true,
                             base::BindRepeating(&RunTabStopTool, deps)));
  methods.push_back(
      MakeSpec("tab.back", Scope::kControl, /*mutates_state=*/true,
               base::BindRepeating(&RunBridgeTool, &tab_actions::Back, deps)));
  methods.push_back(MakeSpec(
      "tab.forward", Scope::kControl, /*mutates_state=*/true,
      base::BindRepeating(&RunBridgeTool, &tab_actions::Forward, deps)));

  // --- split --------------------------------------------------------------
  // The names are spelled out because the published contract and its test
  // compare literals; the static_asserts tie every literal to split_actions.h,
  // so the table and the actions cannot drift apart.
  static_assert(std::string_view(kSplitCreateMethod) == "split.create");
  static_assert(std::string_view(kSplitAddMethod) == "split.add");
  static_assert(std::string_view(kSplitLayoutMethod) == "split.layout");
  static_assert(std::string_view(kSplitRatioMethod) == "split.ratio");
  static_assert(std::string_view(kSplitFocusMethod) == "split.focus");
  static_assert(std::string_view(kSplitDissolveMethod) == "split.dissolve");
  constexpr const char* kSplitMethods[] = {
      "split.create", "split.add",   "split.layout",
      "split.ratio",  "split.focus", "split.dissolve",
  };
  for (const char* method : kSplitMethods) {
    methods.push_back(MakeSpec(
        method, Scope::kControl, /*mutates_state=*/true,
        base::BindRepeating(&RunSplitTool, std::string(method), deps)));
  }

  // --- page (P1) -----------------------------------------------------------
  methods.push_back(
      MakeDeferredSpec("page.wait_for", Scope::kReadContent,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunPageDeferredTool, &WaitFor,
                                           deps)));
  methods.push_back(MakeDeferredSpec(
      "page.pdf", Scope::kReadContent, /*mutates_state=*/false,
      base::BindRepeating(&RunPageDeferredTool, &Pdf, deps)));

  // --- bookmarks / history / downloads ------------------------------------
  methods.push_back(
      MakeSpec("bookmark.list", Scope::kReadContent, /*mutates_state=*/false,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::ListBookmarks, deps)));
  methods.push_back(
      MakeSpec("bookmark.create", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::CreateBookmark, deps)));
  methods.push_back(
      MakeSpec("bookmark.move", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::MoveBookmark, deps)));
  methods.push_back(
      MakeSpec("bookmark.delete", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::DeleteBookmark, deps)));
  methods.push_back(
      MakeDeferredSpec("history.search", Scope::kReadContent,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunProfileDeferredTool,
                                           &library_actions::SearchHistory,
                                           deps)));
  methods.push_back(
      MakeDeferredSpec("history.delete", Scope::kManage,
                       /*mutates_state=*/true,
                       base::BindRepeating(&RunProfileDeferredTool,
                                           &library_actions::DeleteHistory,
                                           deps)));
  methods.push_back(
      MakeSpec("download.list", Scope::kReadContent, /*mutates_state=*/false,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::ListDownloads, deps)));
  methods.push_back(
      MakeSpec("download.pause", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::PauseDownload, deps)));
  methods.push_back(
      MakeSpec("download.resume", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::ResumeDownload, deps)));
  methods.push_back(
      MakeSpec("download.cancel", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::CancelDownload, deps)));
  methods.push_back(
      MakeSpec("download.open", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &library_actions::OpenDownload, deps)));

  // --- extensions ---------------------------------------------------------
  methods.push_back(
      MakeSpec("extension.list", Scope::kReadStructure,
               /*mutates_state=*/false,
               base::BindRepeating(&RunProfileNoParamsTool, &List, deps)));
  methods.push_back(MakeSpec(
      "extension.enable", Scope::kAdmin, /*mutates_state=*/true,
      base::BindRepeating(&RunExtensionEnabledTool, /*enabled=*/true, deps)));
  methods.push_back(MakeSpec(
      "extension.disable", Scope::kAdmin, /*mutates_state=*/true,
      base::BindRepeating(&RunExtensionEnabledTool, /*enabled=*/false, deps)));
  methods.push_back(
      MakeDeferredSpec("extension.install", Scope::kAdmin,
                       /*mutates_state=*/true,
                       base::BindRepeating(&RunProfileDeferredTool,
                                           &InstallDeferred, deps)));
  methods.push_back(
      MakeSpec("extension.uninstall", Scope::kAdmin, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool, &Uninstall, deps)));

  // --- settings / privacy -------------------------------------------------
  methods.push_back(
      MakeSpec("settings.get", Scope::kReadStructure, /*mutates_state=*/false,
               base::BindRepeating(&RunProfileTool,
                                   &settings_actions::GetSetting, deps)));
  methods.push_back(
      MakeSpec("settings.set", Scope::kAdmin, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &settings_actions::SetSetting, deps)));
  methods.push_back(MakeReadWriteSpec(
      "privacy.mode", Scope::kReadStructure, "mode",
      base::BindRepeating(&RunPrivacyModeTool, deps)));

  // --- session / sync -----------------------------------------------------
  methods.push_back(
      MakeSpec("session.list", Scope::kReadStructure, /*mutates_state=*/false,
               base::BindRepeating(&RunProfileTool,
                                   &session_actions::ListSessions, deps)));
  methods.push_back(
      MakeSpec("session.restore", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &session_actions::RestoreSession, deps)));
  methods.push_back(
      MakeSpec("session.save", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &session_actions::SaveSession, deps)));
  methods.push_back(MakeSpec("sync.status", Scope::kReadStructure,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunSyncStatusTool, deps)));
  methods.push_back(
      MakeSpec("sync.trigger", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunProfileTool,
                                   &session_actions::TriggerSync, deps)));

  // --- devtools / http auth ----------------------------------------------
  methods.push_back(
      MakeSpec("devtools.open", Scope::kManage, /*mutates_state=*/true,
               base::BindRepeating(&RunPageTool,
                                   &devtools_actions::OpenDevTools, deps)));
  methods.push_back(MakeReadWriteSpec(
      "devtools.header_rules", Scope::kManage, "rules",
      base::BindRepeating(&RunProfileContentsTool,
                          &devtools_actions::DeveloperHeaderRules, deps)));
  methods.push_back(
      MakeDeferredSpec("devtools.cookies", Scope::kReadContent,
                       /*mutates_state=*/false,
                       base::BindRepeating(&RunProfileContentsDeferredTool,
                                           &cookie_actions::DeveloperCookies,
                                           deps)));
  methods.push_back(MakeSpec(
      "http_auth.list", Scope::kReadStructure, /*mutates_state=*/false,
      base::BindRepeating(&RunProfileTool,
                          &devtools_actions::ListHttpAuthCredentials, deps)));
  methods.push_back(MakeSpec(
      "http_auth.add", Scope::kManage, /*mutates_state=*/true,
      base::BindRepeating(&RunProfileTool,
                          &devtools_actions::AddHttpAuthCredential, deps)));
  methods.push_back(MakeSpec(
      "http_auth.remove", Scope::kManage, /*mutates_state=*/true,
      base::BindRepeating(&RunProfileTool,
                          &devtools_actions::RemoveHttpAuthCredential, deps)));

  // --- P12 / Z7: snapshot, frames, console, input with change report,
  // pointer tools and folders (control_registry_agent.cc) -----------------
  AppendAgentTools(methods, deps);

  // --- events -------------------------------------------------------------
  // EventBridge observes every change, but ACP/1 has no per-connection
  // notification channel on the server side yet, so a subscription could never
  // be delivered. Answering `ok` and dropping events would be a lie.
  methods.push_back(
      MakeSpec("events.subscribe", Scope::kReadContent, /*mutates_state=*/false,
               base::BindRepeating(&RunEventsSubscribeTool, deps)));
  methods.push_back(MakeSpec("events.unsubscribe", Scope::kReadContent,
                             /*mutates_state=*/false,
                             base::BindRepeating(&RunEventsUnsubscribeTool,
                                                 deps)));

  return methods;
}

}  // namespace ahoi::control
