// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_TAB_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_TAB_ACTIONS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace ahoi {

class SessionBridge;
class WorkspaceService;

// WP-04 of docs/design/2026-10-29-mcp-control-surface.md: the `tab.*` and
// `workspace.*` mutations as one action layer. Every function calls the same
// service the UI calls (SessionBridge, TabStripModel, WorkspaceService,
// chrome::NavigateParams) and keeps no state of its own: the tree store,
// WorkspaceService and TabStripModel stay the only authorities.
//
// A handler never guesses a result. Actions whose service finishes on a later
// task (archive, restore, workspace delete with its before-unload question,
// navigate) report their accepted outcome here and the durable outcome through
// `Completion`; the caller must not treat the immediate result as the final
// one. Passing no `Completion` is allowed: the effect still happens and stays
// observable through `tab.list`/`workspace.list`.
//
// Tab actions live in tab_actions.cc, workspace actions in
// tab_workspace_actions.cc; both files share the helpers below so one
// condition always maps to the same protocol code.
namespace control::tab_actions {

// The trailing result of an action whose service completes asynchronously.
using Completion = base::OnceCallback<void(ControlResult)>;

// --- Shared helpers --------------------------------------------------------

ControlResult Fail(ErrorCode code, std::string message);
ControlResult InvalidParams(std::string message);
// `{"ok": true}` plus, for the actions that name one, their identity field.
ControlResult Ok();
ControlResult OkWith(std::string_view key, std::string value);
// Runs `completion` when the caller asked for the durable outcome.
void ReportCompletion(Completion completion, ControlResult result);

// A missing service is an internal condition, never the caller's fault. The
// registry resolves both services from the profile of the target window.
std::optional<ControlResult> RequireBridge(SessionBridge* bridge);
// Actions that read or write the persistent tree also need the loaded tree.
std::optional<ControlResult> RequireReadyBridge(SessionBridge* bridge);

// The live workspace row of `workspace_id`, or null.
const tab_tree::Workspace* FindWorkspace(const WorkspaceService* service,
                                         const base::Uuid& workspace_id);

// --- Parameter readers -----------------------------------------------------
// Pure schema validation with the exact error codes of
// schemas/control-tools.json. `std::nullopt` means "accepted"; a value is the
// finished error result. They never touch browser state, so the control
// contract is testable without a browser.

// A required non-empty string member.
std::optional<ControlResult> ReadRequiredString(const ControlParams& params,
                                                std::string_view key,
                                                std::string* value);
// A required UUID member.
std::optional<ControlResult> ReadRequiredUuid(const ControlParams& params,
                                              std::string_view key,
                                              base::Uuid* value);
// An optional boolean member; `default_value` applies when it is absent.
std::optional<ControlResult> ReadOptionalBool(const ControlParams& params,
                                              std::string_view key,
                                              bool default_value,
                                              bool* value);
// An optional integer member at or above `minimum`.
std::optional<ControlResult> ReadOptionalInt(const ControlParams& params,
                                             std::string_view key,
                                             int minimum,
                                             std::optional<int>* value);
// An optional UUID member.
std::optional<ControlResult> ReadOptionalUuid(const ControlParams& params,
                                              std::string_view key,
                                              std::optional<base::Uuid>* value);
// `url` is required and must be a navigable browser URL. Schemes that would
// read local files or execute script in this tab stay outside the surface.
std::optional<ControlResult> ReadNavigationUrl(const ControlParams& params,
                                               GURL* url);
// `confirm` is required and must be exactly `true`; anything else is
// invalid_params and leaves the state unchanged.
std::optional<ControlResult> ReadConfirm(const ControlParams& params);
// `name` is required, 1..120 characters.
std::optional<ControlResult> ReadWorkspaceName(const ControlParams& params,
                                               std::u16string* name);
// Resolves the required `workspaceId` member to its current row.
std::optional<ControlResult> ReadWorkspace(const ControlParams& params,
                                           WorkspaceService* service,
                                           tab_tree::Workspace* workspace);
// Maps a tree-store result to the protocol code. `std::nullopt` is success.
std::optional<ControlResult> MapStoreResult(
    tab_tree::TabTreeStore::Result result,
    std::string_view what);
// Where DropTreeNode puts a row relative to its destination node.
enum class TreeDrop { kInside, kBefore, kAfter };
// Moves `node_id` through the sidebar's own drop handler, which checks the
// destination (folder type, cycles) and derives the sort key. Without
// `target_id`, kInside is the end of the workspace root. nullopt = applied.
std::optional<ControlResult> DropTreeNode(tab_tree::TabTreeStore* store,
                                          const base::Uuid& node_id,
                                          const base::Uuid& workspace_id,
                                          std::optional<base::Uuid> target_id,
                                          TreeDrop position,
                                          base::Time now);
// Creates a folder at the end of `parent_id` or of the workspace root, as the
// sidebar's "New folder" does. nullopt = created and `*folder_id` set.
std::optional<ControlResult> CreateTreeFolder(
    tab_tree::TabTreeStore* store,
    const base::Uuid& workspace_id,
    std::optional<base::Uuid> parent_id,
    std::u16string title,
    base::Time now,
    base::Uuid* folder_id);

// --- Identity --------------------------------------------------------------

// Resolves a published tab id: a shared tree UUID (saved and temporary pages)
// or a process-local "runtime:<handle>". Null for an unknown id.
tabs::TabInterface* ResolveTab(SessionBridge* bridge, std::string_view tab_id);

// The id `tab.list` and every other action accept for `tab`: its shared tree
// UUID, or the process-local runtime handle when no node exists yet.
std::string TabIdForTab(const SessionBridge& bridge,
                        const tabs::TabInterface& tab);

// --- tab.* ----------------------------------------------------------------

ControlResult Open(BrowserWindowInterface* window,
                   SessionBridge* bridge,
                   WorkspaceService* workspace_service,
                   const ControlParams& params);
ControlResult Close(SessionBridge* bridge, const ControlParams& params);
ControlResult Activate(SessionBridge* bridge, const ControlParams& params);
ControlResult Move(SessionBridge* bridge, const ControlParams& params);
ControlResult Save(SessionBridge* bridge, const ControlParams& params);
ControlResult Archive(BrowserWindowInterface* window,
                      SessionBridge* bridge,
                      const ControlParams& params,
                      Completion completion);
ControlResult Restore(SessionBridge* bridge,
                      const ControlParams& params,
                      Completion completion);
ControlResult Sleep(SessionBridge* bridge, const ControlParams& params);
ControlResult Wake(SessionBridge* bridge, const ControlParams& params);
ControlResult Duplicate(SessionBridge* bridge, const ControlParams& params);
enum class NavigationWait { kCommit, kDomContentLoaded, kLoad };

// Reports `committedUrl` to `completion` once the navigation `navigation_id` in
// `contents` committed and `wait` is met, and an error when it does not commit,
// `budget` runs out or the tab closes.
void WaitForNavigation(content::WebContents* contents,
                       NavigationWait wait,
                       int64_t navigation_id,
                       base::TimeDelta budget,
                       Completion completion);

ControlResult Navigate(SessionBridge* bridge,
                       const ControlParams& params,
                       Completion completion);
ControlResult Reload(SessionBridge* bridge, const ControlParams& params);
ControlResult Back(SessionBridge* bridge, const ControlParams& params);
ControlResult Forward(SessionBridge* bridge, const ControlParams& params);

// --- workspace.* (tab_workspace_actions.cc) --------------------------------

ControlResult CreateWorkspace(SessionBridge* bridge,
                              const ControlParams& params);
ControlResult RenameWorkspace(SessionBridge* bridge,
                              WorkspaceService* workspace_service,
                              const ControlParams& params);
ControlResult ActivateWorkspace(BrowserWindowInterface* window,
                                SessionBridge* bridge,
                                WorkspaceService* workspace_service,
                                const ControlParams& params);
ControlResult DeleteWorkspace(SessionBridge* bridge,
                              WorkspaceService* workspace_service,
                              const ControlParams& params,
                              Completion completion);

}  // namespace control::tab_actions
}  // namespace ahoi

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_TAB_ACTIONS_H_
