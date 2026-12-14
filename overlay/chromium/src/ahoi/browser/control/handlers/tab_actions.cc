// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/tab_actions.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/tab_archive_reason.h"
#include "ahoi/browser/memory/tab_sleeping.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/shared_workspace_structure_types.h"
#include "ahoi/browser/sync/workspace_structure_sync.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/token.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "third_party/blink/public/common/chrome_debug_urls.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::control::tab_actions {
namespace {

using Store = tab_tree::TabTreeStore;
using DropResult = sidebar::SidebarTreeController::DropValidationResult;

// Workspace names are bounded by schemas/control-tools.json (maxLength 120).
constexpr size_t kMaxWorkspaceNameLength = 120;

// What `tab.navigate` waits at most for its condition.
constexpr base::TimeDelta kNavigationBudget = base::Seconds(30);

// The surface navigates browser URLs only: `javascript:` would run script in
// the tab and `file:` would read local files (docs/CONTROL.md section 8).
bool IsNavigableScheme(const GURL& url) {
  return url.is_valid() && !url.is_empty() &&
         (url.SchemeIs("http") || url.SchemeIs("https") ||
          url.SchemeIs("chrome") || url.SchemeIs("about"));
}

// The browser-side half of content's private IsDebugURL (debug_urls.cc); the
// renderer-side half is public as blink::IsRendererDebugURL.
constexpr std::string_view kBrowserDebugUrls[] = {
    blink::kChromeUIBrowserCrashURL,
    blink::kChromeUIBrowserDcheckURL,
    blink::kChromeUIBrowserUIHang,
    blink::kChromeUIDelayedBrowserUIHang,
    blink::kChromeUIGpuCleanURL,
    blink::kChromeUIGpuCrashURL,
    blink::kChromeUIGpuHangURL,
    blink::kChromeUIMemoryPressureCriticalURL,
    blink::kChromeUIMemoryPressureModerateURL,
};

// These never reach a page: Chromium's navigator quits or restarts the browser
// on the first two (browser_about_handler.cc) and crashes or hangs a process on
// the debug URLs. Each has its own scope and confirmation, or none on purpose.
bool IsEffectUrl(const GURL& requested) {
  // The browser rewrites `about:name` to `chrome://name/` before it navigates.
  const GURL url = requested.SchemeIs("about")
                       ? GURL(base::StrCat({"chrome://", requested.path()}))
                       : requested;
  const std::string_view host = url.host();
  return (url.SchemeIs("chrome") && (host == "quit" || host == "restart")) ||
         blink::IsRendererDebugURL(url) ||
         std::ranges::contains(kBrowserDebugUrls, url.spec());
}

// Resolves the required `tabId` member. `*tab` is set on success; every error
// is a finished result, so callers only forward it.
std::optional<ControlResult> ReadTab(const ControlParams& params,
                                     SessionBridge* bridge,
                                     tabs::TabInterface** tab) {
  std::string tab_id;
  if (auto error = ReadRequiredString(params, "tabId", &tab_id)) return error;
  if (auto error = RequireBridge(bridge)) return error;
  *tab = ResolveTab(bridge, tab_id);
  if (!*tab) return Fail(ErrorCode::kNotFound, "unknown tabId");
  return std::nullopt;
}

// A split's member rows. `splitId` is the native split token a tab reports as
// its split (TabInterface::GetSplit()->ToString()), which `tab.list` publishes.
std::vector<base::Uuid> SplitGroupNodes(BrowserWindowInterface* window,
                                        SessionBridge& bridge,
                                        std::string_view split_id) {
  const std::optional<base::Token> token = base::Token::FromString(split_id);
  TabStripModel* model = window ? window->GetTabStripModel() : nullptr;
  if (!token || !model) return {};
  split_tabs::SplitTabData* split =
      model->GetSplitData(split_tabs::SplitTabId::FromRawToken(*token));
  if (!split) return {};
  std::vector<base::Uuid> nodes;
  for (tabs::TabInterface* member : split->ListTabs()) {
    const std::optional<base::Uuid> node_id =
        member ? bridge.FindSharedTreeNodeIdForTab(member) : std::nullopt;
    if (!node_id) return {};
    nodes.push_back(*node_id);
  }
  return nodes;
}

// The archive entry id of `group`: the snapshot identity
// (sync::ArchiveIdForSnapshot) the structure controller derives when it writes
// the entry, so the caller learns the id in the same call while the entry
// itself is written on a later task.
std::optional<base::Uuid> ArchiveIdForGroup(
    BrowserWindowInterface* window,
    SessionBridge& bridge,
    const std::vector<base::Uuid>& group) {
  if (group.empty()) return std::nullopt;
  sync::SharedArchiveSnapshot snapshot;
  for (const base::Uuid& node_id : group) {
    tab_tree::TreeNode node;
    if (bridge.tab_tree_store()->GetNode(node_id, &node) != Store::Result::kOk)
      return std::nullopt;
    const std::optional<sync::SharedTabTarget> target =
        tab_tree::GetSharedPageTarget(node);
    if (!target) return std::nullopt;
    snapshot.workspace_id = node.workspace_id;
    snapshot.pages.push_back(
        {node.id, node.parent_id, node.sort_key,
         base::UTF16ToUTF8(tab_tree::GetSharedPageTitle(node)), *target,
         tab_tree::GetSharedHomeTarget(node)});
  }
  if (snapshot.pages.size() > 1) {
    // A split archives as one entry, so its id needs the stored split record;
    // the bridge's read-only capture is the authority for it.
    std::vector<tab_tree::TreeNode> nodes;
    std::vector<sync::SharedSplitMetadata> splits;
    uint64_t generation = 0;
    if (!window || !bridge.CaptureWorkspaceOrganization(
                       window, snapshot.workspace_id, &nodes, &splits,
                       &generation))
      return std::nullopt;
    const auto split = std::ranges::find_if(
        splits, [&group](const sync::SharedSplitMetadata& candidate) {
          return candidate.topology.member_ids == group;
        });
    if (split == splits.end()) return std::nullopt;
    snapshot.split = *split;
  }
  return sync::ArchiveIdForSnapshot(snapshot);
}

// Maps a sidebar drop verdict to the protocol code (nullopt = applied).
std::optional<ControlResult> MapDropResult(
    const sidebar::SidebarTreeController::DropExecutionResult& result) {
  switch (result.validation) {
    case DropResult::kAllowed:
      return MapStoreResult(result.store_result, "the move");
    case DropResult::kNoOp:
      return std::nullopt;
    case DropResult::kSourceNotFound:
    case DropResult::kTargetNotFound:
      return Fail(ErrorCode::kNotFound, "the tab or folder is gone");
    case DropResult::kTargetNotFolder:
      return InvalidParams("intoFolderId is not a folder");
    case DropResult::kInvalidArgument:
      return InvalidParams("intoFolderId is not a valid destination");
    case DropResult::kCycle:
      return Fail(ErrorCode::kConflict, "the folder is a descendant");
    case DropResult::kNoOrderingSpace:
      return Fail(ErrorCode::kConflict, "no ordering space in that folder");
    case DropResult::kStoreError:
      return Fail(ErrorCode::kInternal, "the move could not be written");
  }
  return Fail(ErrorCode::kInternal, "the move failed");
}

}  // namespace

// --- Shared helpers --------------------------------------------------------

ControlResult Fail(ErrorCode code, std::string message) {
  return ControlResult::Error(ErrorCodeToString(code), std::move(message));
}

ControlResult InvalidParams(std::string message) {
  return Fail(ErrorCode::kInvalidParams, std::move(message));
}

ControlResult Ok() {
  base::DictValue dict;
  dict.Set("ok", true);
  return ControlResult::Success(std::move(dict));
}

ControlResult OkWith(std::string_view key, std::string value) {
  base::DictValue dict;
  dict.Set("ok", true);
  dict.Set(key, std::move(value));
  return ControlResult::Success(std::move(dict));
}

void ReportCompletion(Completion completion, ControlResult result) {
  if (completion) std::move(completion).Run(std::move(result));
}

std::optional<ControlResult> RequireBridge(SessionBridge* bridge) {
  if (!bridge) return Fail(ErrorCode::kInternal, "no session bridge");
  return std::nullopt;
}

std::optional<ControlResult> RequireReadyBridge(SessionBridge* bridge) {
  if (auto error = RequireBridge(bridge)) return error;
  if (!bridge->is_ready())
    return Fail(ErrorCode::kInternal, "the tab tree is not ready yet");
  return std::nullopt;
}

const tab_tree::Workspace* FindWorkspace(const WorkspaceService* service,
                                         const base::Uuid& workspace_id) {
  if (!service) return nullptr;
  const auto& workspaces = service->ordered_workspaces();
  const auto found =
      std::ranges::find(workspaces, workspace_id, &tab_tree::Workspace::id);
  return found == workspaces.end() ? nullptr : &*found;
}

// --- Parameter readers -----------------------------------------------------

std::optional<ControlResult> ReadRequiredString(const ControlParams& params,
                                                std::string_view key,
                                                std::string* value) {
  const base::Value* member = params.Find(key);
  if (!member) return InvalidParams(base::StrCat({key, " is required"}));
  const std::string* text = member->GetIfString();
  if (!text || text->empty())
    return InvalidParams(base::StrCat({key, " must be a non-empty string"}));
  *value = *text;
  return std::nullopt;
}

std::optional<ControlResult> ReadRequiredUuid(const ControlParams& params,
                                              std::string_view key,
                                              base::Uuid* value) {
  std::optional<base::Uuid> id;
  if (auto error = ReadOptionalUuid(params, key, &id)) return error;
  if (!id) return InvalidParams(base::StrCat({key, " is required"}));
  *value = *id;
  return std::nullopt;
}

std::optional<ControlResult> ReadOptionalBool(const ControlParams& params,
                                              std::string_view key,
                                              bool default_value,
                                              bool* value) {
  const base::Value* member = params.Find(key);
  const std::optional<bool> flag = member ? member->GetIfBool() : default_value;
  if (!flag) return InvalidParams(base::StrCat({key, " must be a boolean"}));
  *value = *flag;
  return std::nullopt;
}

std::optional<ControlResult> ReadOptionalInt(const ControlParams& params,
                                             std::string_view key,
                                             int minimum,
                                             std::optional<int>* value) {
  const base::Value* member = params.Find(key);
  if (!member) {
    value->reset();
    return std::nullopt;
  }
  const std::optional<int> number = member->GetIfInt();
  if (!number || *number < minimum)
    return InvalidParams(base::StrCat({key, " must be an integer >= ",
                                       base::NumberToString(minimum)}));
  *value = *number;
  return std::nullopt;
}

std::optional<ControlResult> ReadOptionalUuid(
    const ControlParams& params,
    std::string_view key,
    std::optional<base::Uuid>* value) {
  const base::Value* member = params.Find(key);
  if (!member) {
    value->reset();
    return std::nullopt;
  }
  const std::string* text = member->GetIfString();
  const base::Uuid id = text ? base::Uuid::ParseLowercase(*text) : base::Uuid();
  if (!id.is_valid())
    return InvalidParams(base::StrCat({key, " must be a UUID"}));
  *value = id;
  return std::nullopt;
}

std::optional<ControlResult> ReadNavigationUrl(const ControlParams& params,
                                               GURL* url) {
  std::string text;
  if (auto error = ReadRequiredString(params, "url", &text)) return error;
  const GURL parsed(text);
  if (!parsed.is_valid() || parsed.is_empty())
    return InvalidParams("url must be a valid absolute URL");
  if (!IsNavigableScheme(parsed))
    return Fail(ErrorCode::kUnsupported,
                base::StrCat({"the scheme of ", parsed.scheme(),
                              " URLs is outside the control surface"}));
  if (IsEffectUrl(parsed))
    return Fail(ErrorCode::kUnsupported,
                "this URL acts on the browser and is not a page");
  *url = parsed;
  return std::nullopt;
}

std::optional<ControlResult> ReadConfirm(const ControlParams& params) {
  const base::Value* member = params.Find("confirm");
  if (!member || member->GetIfBool() != true)
    return InvalidParams("confirm must be true for this action");
  return std::nullopt;
}

std::optional<ControlResult> ReadWorkspaceName(const ControlParams& params,
                                               std::u16string* name) {
  std::string text;
  if (auto error = ReadRequiredString(params, "name", &text)) return error;
  if (!base::IsStringUTF8(text)) return InvalidParams("name must be UTF-8");
  std::u16string parsed = base::UTF8ToUTF16(text);
  if (parsed.size() > kMaxWorkspaceNameLength)
    return InvalidParams("name must be at most 120 characters");
  *name = std::move(parsed);
  return std::nullopt;
}

std::optional<ControlResult> ReadWorkspace(const ControlParams& params,
                                           WorkspaceService* service,
                                           tab_tree::Workspace* workspace) {
  base::Uuid workspace_id;
  if (auto error = ReadRequiredUuid(params, "workspaceId", &workspace_id))
    return error;
  if (!service) return Fail(ErrorCode::kInternal, "no workspace service");
  const tab_tree::Workspace* found = FindWorkspace(service, workspace_id);
  if (!found) return Fail(ErrorCode::kNotFound, "unknown workspaceId");
  *workspace = *found;
  return std::nullopt;
}

std::optional<ControlResult> MapStoreResult(Store::Result result,
                                            std::string_view what) {
  switch (result) {
    case Store::Result::kOk:
      return std::nullopt;
    case Store::Result::kNotFound:
      return Fail(ErrorCode::kNotFound, base::StrCat({what, " was not found"}));
    case Store::Result::kInvalidArgument:
    case Store::Result::kAlreadyExists:
    case Store::Result::kCycle:
    case Store::Result::kNothingToUndo:
    case Store::Result::kCancelled:
      return Fail(ErrorCode::kConflict,
                  base::StrCat({what, " conflicts with the state"}));
    case Store::Result::kNotInitialized:
    case Store::Result::kDatabaseError:
      return Fail(ErrorCode::kInternal,
                  base::StrCat({what, " could not be written"}));
  }
  return Fail(ErrorCode::kInternal, base::StrCat({what, " failed"}));
}

std::optional<ControlResult> DropTreeNode(Store* store,
                                          const base::Uuid& node_id,
                                          const base::Uuid& workspace_id,
                                          std::optional<base::Uuid> target_id,
                                          TreeDrop position,
                                          base::Time now) {
  using Controller = sidebar::SidebarTreeController;
  using enum Controller::DropPosition;
  constexpr std::array kWhere = {kInside, kBefore, kAfter};  // TreeDrop order
  return MapDropResult(Controller(store).PerformDrop(
      node_id, {workspace_id, target_id, kWhere[static_cast<int>(position)]},
      Controller::DropOperation::kMove, now));
}

std::optional<ControlResult> CreateTreeFolder(
    Store* store,
    const base::Uuid& workspace_id,
    std::optional<base::Uuid> parent_id,
    std::u16string title,
    base::Time now,
    base::Uuid* folder_id) {
  sidebar::SidebarTreeController controller(store);  // places into its view
  if (auto error = MapStoreResult(controller.ActivateWorkspace(workspace_id),
                                  "the workspace"))
    return error;
  return MapStoreResult(
      controller.CreateFolder(parent_id, std::move(title), now, folder_id),
      "the folder");
}

// --- Identity --------------------------------------------------------------

tabs::TabInterface* ResolveTab(SessionBridge* bridge,
                               std::string_view tab_id) {
  return bridge ? bridge->FindTabForOpenTabStableId(tab_id) : nullptr;
}

std::string TabIdForTab(const SessionBridge& bridge,
                        const tabs::TabInterface& tab) {
  if (const std::optional<base::Uuid> node_id =
          bridge.FindSharedTreeNodeIdForTab(&tab))
    return node_id->AsLowercaseString();
  return base::StrCat(
      {"runtime:", base::NumberToString(tab.GetHandle().raw_value())});
}

// --- tab.* -----------------------------------------------------------------

ControlResult Open(BrowserWindowInterface* window,
                   SessionBridge* bridge,
                   WorkspaceService* workspace_service,
                   const ControlParams& params) {
  GURL url;
  std::optional<base::Uuid> workspace_id;
  std::optional<int> index;
  bool background = false;
  if (auto error = ReadNavigationUrl(params, &url)) return std::move(*error);
  if (auto error = ReadOptionalUuid(params, "workspaceId", &workspace_id))
    return std::move(*error);
  if (auto error = ReadOptionalInt(params, "index", 0, &index)) return std::move(*error);
  if (auto error = ReadOptionalBool(params, "background", false, &background))
    return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  if (!window) return Fail(ErrorCode::kNotFound, "unknown windowId");
  TabStripModel* model = window->GetTabStripModel();
  if (!model) return Fail(ErrorCode::kNotFound, "the window has no tab strip");
  // The new tab may take any position up to the current end of the strip.
  if (index && *index > model->count())
    return InvalidParams(base::StrCat({"index must be at most ",
                                       base::NumberToString(model->count())}));
  if (workspace_id) {
    if (!FindWorkspace(workspace_service, *workspace_id))
      return Fail(ErrorCode::kNotFound, "unknown workspaceId");
    if (!bridge->SetActiveWorkspaceForWindow(
            window, *workspace_id,
            WorkspaceActivationSource::kDataReconciliation))
      return Fail(ErrorCode::kConflict, "the workspace did not switch");
  }

  NavigateParams navigation(
      window, url,
      ui::PageTransitionFromInt(ui::PAGE_TRANSITION_TYPED |
                                ui::PAGE_TRANSITION_FROM_ADDRESS_BAR));
  navigation.disposition = background
                               ? WindowOpenDisposition::kNewBackgroundTab
                               : WindowOpenDisposition::kNewForegroundTab;
  ::Navigate(&navigation);
  content::WebContents* contents = navigation.navigated_or_inserted_contents;
  if (!contents) return Fail(ErrorCode::kConflict, "the tab did not open");
  tabs::TabInterface* tab = bridge->FindTabByWebContents(contents);
  if (!tab) return Fail(ErrorCode::kInternal, "the tab is not tracked");
  if (index) {
    TabStripModel* tab_model = bridge->FindTabStripModelForTab(tab);
    const int current =
        tab_model ? tab_model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (current != TabStripModel::kNoTab) {
      tab_model->MoveWebContentsAt(current, *index,
                                   /*select_after_move=*/false);
    }
  }
  return OkWith("tabId", TabIdForTab(*bridge, *tab));
}

ControlResult Close(SessionBridge* bridge, const ControlParams& params) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  // The UI's own close path: TabInterface::Close() runs
  // TabStripModel::CloseWebContents(CLOSE_NONE), which dissolves a split the
  // same way the tab's close button does.
  tab->Close();
  return Ok();
}

ControlResult Activate(SessionBridge* bridge, const ControlParams& params) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  // Selects the tab's workspace first so a caller never leaves the active tab
  // hidden in another workspace (single-writer rule, session_bridge.h).
  if (!bridge->ActivateTabInItsWorkspace(
          tab, WorkspaceActivationSource::kDataReconciliation,
          /*user_gesture=*/false))
    return Fail(ErrorCode::kConflict, "the tab could not be activated");
  return Ok();
}

ControlResult Move(SessionBridge* bridge, const ControlParams& params) {
  std::optional<int> index;
  std::optional<base::Uuid> folder_id;
  if (auto error = ReadOptionalInt(params, "index", 0, &index)) return std::move(*error);
  if (auto error = ReadOptionalUuid(params, "intoFolderId", &folder_id))
    return std::move(*error);
  if (index.has_value() == folder_id.has_value())
    return InvalidParams("exactly one of index and intoFolderId is required");
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  TabStripModel* model = bridge->FindTabStripModelForTab(tab);
  const int current = model ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (current == TabStripModel::kNoTab)
    return Fail(ErrorCode::kConflict, "the tab is not in a tab strip");
  if (index) {
    if (*index >= model->count())
      return InvalidParams(base::StrCat(
          {"index must be below ", base::NumberToString(model->count())}));
    model->MoveWebContentsAt(current, *index, /*select_after_move=*/false);
    return Ok();
  }

  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  const std::optional<base::Uuid> node_id =
      bridge->FindSharedTreeNodeIdForTab(tab);
  tab_tree::TreeNode node;
  tab_tree::TreeNode folder;
  if (!node_id ||
      bridge->tab_tree_store()->GetNode(*node_id, &node) != Store::Result::kOk)
    return Fail(ErrorCode::kConflict, "the tab has no tree row to move");
  if (bridge->tab_tree_store()->GetNode(*folder_id, &folder) !=
          Store::Result::kOk ||
      folder.tombstone)
    return Fail(ErrorCode::kNotFound, "unknown intoFolderId");
  if (folder.workspace_id != node.workspace_id) {
    // A cross-workspace move also re-homes the live tab's website session,
    // which only the sidebar's grouped drop does (BrowserSidebarHostView).
    return Fail(ErrorCode::kUnsupported,
                "moving into another workspace's folder needs the sidebar");
  }
  if (auto error = DropTreeNode(bridge->tab_tree_store(), *node_id,
                                folder.workspace_id, folder.id,
                                TreeDrop::kInside, base::Time::Now()))
    return std::move(*error);
  return Ok();
}

ControlResult Save(SessionBridge* bridge, const ControlParams& params) {
  bool favorite = false;
  if (auto error = ReadOptionalBool(params, "favorite", false, &favorite))
    return std::move(*error);
  // The favorites shelf is a sidebar pref projection; there is no control
  // service for it yet, so the flag is rejected instead of being ignored.
  if (favorite)
    return Fail(ErrorCode::kUnsupported, "favorite is not available yet");
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  const std::optional<base::Uuid> workspace_id =
      bridge->GetWorkspaceForTab(tab);
  if (!window || !workspace_id)
    return Fail(ErrorCode::kConflict, "the tab has no window or workspace");
  // Idempotent: a saved page keeps its row and returns its existing node id.
  const std::optional<base::Uuid> node_id =
      bridge->SaveTabAtWorkspaceRoot(window, tab);
  if (!node_id) return Fail(ErrorCode::kConflict, "the tab was not saved");
  return OkWith("nodeId", node_id->AsLowercaseString());
}

ControlResult Archive(BrowserWindowInterface* window,
                      SessionBridge* bridge,
                      const ControlParams& params,
                      Completion completion) {
  const bool has_tab = params.contains("tabId");
  if (has_tab == params.contains("splitId"))
    return InvalidParams("exactly one of tabId and splitId is required");
  std::string target;
  if (auto error =
          ReadRequiredString(params, has_tab ? "tabId" : "splitId", &target))
    return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);

  std::vector<base::Uuid> group;
  tabs::TabInterface* tab = nullptr;
  if (has_tab) {
    tab = ResolveTab(bridge, target);
    if (!tab) return Fail(ErrorCode::kNotFound, "unknown tabId");
    const std::optional<base::Uuid> node_id =
        bridge->FindSharedTreeNodeIdForTab(tab);
    if (!node_id) return Fail(ErrorCode::kConflict, "the tab has no tree row");
    // A split is archived as a whole, exactly like the sidebar's context menu.
    group = bridge->GetArchivePageGroup(*node_id);
  } else {
    group = SplitGroupNodes(window, *bridge, target);
    if (group.empty()) return Fail(ErrorCode::kNotFound, "unknown splitId");
  }
  if (!bridge->CanArchiveTemporaryPages(group))
    return Fail(ErrorCode::kConflict,
                base::StrCat({"this tab cannot be archived now (",
                              tab ? ArchiveRefusalReason(tab) : "split", ")"}));
  const std::optional<base::Uuid> archive_id =
      ArchiveIdForGroup(window, *bridge, group);
  if (!archive_id)
    return Fail(ErrorCode::kConflict, "no archive identity for this tab");
  const base::Uuid reported_id = *archive_id;
  bridge->ArchiveTemporaryPages(
      group,
      base::BindOnce(
          [](Completion completion, base::Uuid id, bool ok) {
            ReportCompletion(std::move(completion),
                             ok ? OkWith("archiveId", id.AsLowercaseString())
                                : Fail(ErrorCode::kConflict,
                                       "a page refused to close"));
          },
          std::move(completion), reported_id));
  return OkWith("archiveId", reported_id.AsLowercaseString());
}

ControlResult Restore(SessionBridge* bridge,
                      const ControlParams& params,
                      Completion completion) {
  std::string text;
  if (auto error = ReadRequiredString(params, "archiveId", &text))
    return std::move(*error);
  const base::Uuid archive_id = base::Uuid::ParseLowercase(text);
  if (!archive_id.is_valid())
    return InvalidParams("archiveId must be a UUID");
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  const auto entries = bridge->GetArchivedPages();
  const auto entry =
      std::ranges::find(entries, archive_id, &sync::TabArchiveEntryRecord::id);
  if (entry == entries.end())
    return Fail(ErrorCode::kNotFound, "unknown archiveId");
  if (entry->snapshot.pages.empty())
    return Fail(ErrorCode::kConflict, "the entry has no page");
  // Restored pages return as unloaded saved rows; the entry's first page is
  // the stable id `tab.list` then reports.
  const base::Uuid page_id = entry->snapshot.pages.front().tree_node_id;
  bridge->RestoreArchivedPages(
      archive_id,
      base::BindOnce(
          [](Completion completion, base::Uuid id, bool ok) {
            ReportCompletion(std::move(completion),
                             ok ? OkWith("tabId", id.AsLowercaseString())
                                : Fail(ErrorCode::kConflict,
                                       "the entry was not restored"));
          },
          std::move(completion), page_id));
  return OkWith("tabId", page_id.AsLowercaseString());
}

ControlResult Sleep(SessionBridge* bridge, const ControlParams& params) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  // Sleeping is Chromium's discarded-WebContents state; a second call is a
  // no-op so an agent retry stays harmless.
  if (memory::IsTabSleeping(tab)) return Ok();
  if (!memory::SleepTab(tab))
    return Fail(ErrorCode::kConflict, "the tab cannot sleep now");
  return Ok();
}

ControlResult Wake(SessionBridge* bridge, const ControlParams& params) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  if (!memory::IsTabSleeping(tab)) return Ok();
  if (!memory::WakeTab(tab))
    return Fail(ErrorCode::kConflict, "the tab could not be woken");
  return Ok();
}

ControlResult Duplicate(SessionBridge* bridge, const ControlParams& params) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  TabStripModel* model = window ? window->GetTabStripModel() : nullptr;
  const int index = model ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (index == TabStripModel::kNoTab)
    return Fail(ErrorCode::kConflict, "the tab is not in a tab strip");
  // Chromium's native clone: it keeps history and form state, inserts the copy
  // behind the source as a temporary tab and leaves an existing split alone.
  content::WebContents* contents = chrome::DuplicateTabAt(window, index);
  tabs::TabInterface* copy =
      contents ? bridge->FindTabByWebContents(contents) : nullptr;
  if (!copy) return Fail(ErrorCode::kInternal, "the copy is not tracked");
  return OkWith("tabId", TabIdForTab(*bridge, *copy));
}

ControlResult Navigate(SessionBridge* bridge,
                       const ControlParams& params,
                       Completion completion) {
  GURL url;
  if (auto error = ReadNavigationUrl(params, &url)) return std::move(*error);
  NavigationWait wait = NavigationWait::kCommit;
  if (const base::Value* member = params.Find("wait")) {
    const std::string* text = member->GetIfString();
    if (!text) return InvalidParams("wait must be a string");
    if (*text == "commit") {
      wait = NavigationWait::kCommit;
    } else if (*text == "domcontentloaded") {
      wait = NavigationWait::kDomContentLoaded;
    } else if (*text == "load") {
      wait = NavigationWait::kLoad;
    } else {
      return InvalidParams("wait must be commit, domcontentloaded or load");
    }
  }
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  content::WebContents* contents = tab->GetContents();
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  if (!contents || !window)
    return Fail(ErrorCode::kConflict, "the tab has no contents");
  // AUTO_BOOKMARK is the product's programmatic navigation (saved pages, link
  // routing); it keeps a background tab in place instead of promoting it.
  NavigateParams navigation(window, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  navigation.source_contents = contents;
  navigation.disposition = WindowOpenDisposition::kCurrentTab;
  navigation.window_action = NavigateParams::WindowAction::kNoAction;
  const base::WeakPtr<content::NavigationHandle> handle =
      ::Navigate(&navigation);
  if (!handle)
    return Fail(ErrorCode::kConflict, "the navigation did not start");
  const std::string started = handle->GetURL().spec();
  // Navigate moves a URL that a private window may not show into a regular one.
  content::WebContents* target = handle->GetWebContents();
  if (completion && handle->HasCommitted()) {
    const std::string committed = target->GetLastCommittedURL().spec();
    ReportCompletion(std::move(completion), OkWith("committedUrl", committed));
    return OkWith("committedUrl", committed);
  }
  if (completion) {
    WaitForNavigation(target, wait, handle->GetNavigationId(),
                      kNavigationBudget, std::move(completion));
  }
  return OkWith("committedUrl", started);
}

ControlResult Reload(SessionBridge* bridge, const ControlParams& params) {
  bool hard = false;
  if (auto error = ReadOptionalBool(params, "hard", false, &hard))
    return std::move(*error);
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  content::WebContents* contents = tab->GetContents();
  if (!contents) return Fail(ErrorCode::kConflict, "the tab has no contents");
  // The controller call chrome::Reload and chrome::ReloadBypassingCache make
  // for the active tab (chrome/browser/ui/browser_commands.cc).
  contents->GetController().Reload(
      hard ? content::ReloadType::BYPASSING_CACHE
           : content::ReloadType::NORMAL,
      /*check_for_repost=*/true);
  return Ok();
}

namespace {

// chrome::GoBack/GoForward for the named tab, with the history precondition
// reported instead of silently ignored.
ControlResult HistoryStep(SessionBridge* bridge,
                          const ControlParams& params,
                          bool forward) {
  tabs::TabInterface* tab = nullptr;
  if (auto error = ReadTab(params, bridge, &tab)) return std::move(*error);
  content::WebContents* contents = tab->GetContents();
  if (!contents) return Fail(ErrorCode::kConflict, "the tab has no contents");
  if (forward) {
    if (!chrome::CanGoForward(contents))
      return Fail(ErrorCode::kConflict, "no later history entry");
    chrome::GoForward(contents);
  } else {
    if (!chrome::CanGoBack(contents))
      return Fail(ErrorCode::kConflict, "no earlier history entry");
    chrome::GoBack(contents);
  }
  return Ok();
}

}  // namespace

ControlResult Back(SessionBridge* bridge, const ControlParams& params) {
  return HistoryStep(bridge, params, /*forward=*/false);
}

ControlResult Forward(SessionBridge* bridge, const ControlParams& params) {
  return HistoryStep(bridge, params, /*forward=*/true);
}

}  // namespace control::tab_actions
