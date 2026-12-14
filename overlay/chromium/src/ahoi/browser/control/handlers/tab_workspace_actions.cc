// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/tab_actions.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace ahoi::control::tab_actions {

ControlResult CreateWorkspace(SessionBridge* bridge,
                              const ControlParams& params) {
  base::Uuid window_id;
  std::u16string name;
  if (auto error = ReadRequiredUuid(params, "windowId", &window_id))
    return std::move(*error);
  if (auto error = ReadWorkspaceName(params, &name)) return std::move(*error);
  std::u16string icon;
  if (const base::Value* member = params.Find("icon")) {
    const std::string* text = member->GetIfString();
    if (!text || !base::IsStringUTF8(*text))
      return InvalidParams("icon must be a valid UTF-8 string");
    icon = base::UTF8ToUTF16(*text);
  }
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  // Workspaces are profile-scoped; windowId names the window the new workspace
  // becomes visible in, so that window must exist.
  if (!bridge->FindWindowById(window_id))
    return Fail(ErrorCode::kNotFound, "unknown windowId");
  const std::optional<base::Uuid> created =
      bridge->CreateWorkspace(std::move(name), std::move(icon), std::nullopt);
  if (!created) return Fail(ErrorCode::kInternal, "the workspace was not made");
  return OkWith("workspaceId", created->AsLowercaseString());
}

ControlResult RenameWorkspace(SessionBridge* bridge,
                              WorkspaceService* workspace_service,
                              const ControlParams& params) {
  std::u16string name;
  tab_tree::Workspace workspace;
  if (auto error = ReadWorkspaceName(params, &name)) return std::move(*error);
  if (auto error = ReadWorkspace(params, workspace_service, &workspace))
    return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  // The presentation call replaces name, icon and accent together; keep the
  // row's current icon and accent instead of clearing them.
  if (auto error = MapStoreResult(
          bridge->UpdateWorkspacePresentation(workspace.id, std::move(name),
                                              workspace.icon,
                                              workspace.accent_argb),
          "the rename"))
    return std::move(*error);
  return Ok();
}

ControlResult ActivateWorkspace(BrowserWindowInterface* window,
                                SessionBridge* bridge,
                                WorkspaceService* workspace_service,
                                const ControlParams& params) {
  tab_tree::Workspace workspace;
  if (auto error = ReadWorkspace(params, workspace_service, &workspace))
    return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  if (!window) return Fail(ErrorCode::kNotFound, "unknown windowId");
  // The same single writer the sidebar and the command bar use: the switch
  // goes through WorkspaceService, never around it.
  if (!bridge->SetActiveWorkspaceForWindow(
          window, workspace.id, WorkspaceActivationSource::kDataReconciliation))
    return Fail(ErrorCode::kConflict, "the workspace did not switch");
  return Ok();
}

ControlResult DeleteWorkspace(SessionBridge* bridge,
                              WorkspaceService* workspace_service,
                              const ControlParams& params,
                              Completion completion) {
  tab_tree::Workspace workspace;
  if (auto error = ReadConfirm(params)) return std::move(*error);
  if (auto error = ReadWorkspace(params, workspace_service, &workspace))
    return std::move(*error);
  if (auto error = RequireReadyBridge(bridge)) return std::move(*error);
  if (workspace_service->ordered_workspaces().size() <= 1)
    return Fail(ErrorCode::kConflict, "the last workspace cannot be deleted");

  // A workspace with its own website sessions asks its pages as one group;
  // that answer arrives on a later task. Without such pages the bridge commits
  // synchronously, so the caller gets the real result here.
  struct Deletion {
    bool synchronous = true;
    std::optional<tab_tree::TabTreeStore::Result> result;
  };
  auto deletion = std::make_shared<Deletion>();
  bridge->DeleteWorkspaceClosingIsolatedPages(
      workspace.id,
      base::BindOnce(
          [](std::shared_ptr<Deletion> state, Completion completion,
             tab_tree::TabTreeStore::Result result) {
            if (state->synchronous) {
              state->result = result;
              return;
            }
            ReportCompletion(
                std::move(completion),
                MapStoreResult(result, "the delete").value_or(Ok()));
          },
          deletion, std::move(completion)));
  deletion->synchronous = false;
  if (deletion->result) {
    if (auto error = MapStoreResult(*deletion->result, "the delete"))
      return std::move(*error);
  }
  return Ok();
}

}  // namespace control::tab_actions
