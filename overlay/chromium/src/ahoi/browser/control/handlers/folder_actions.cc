// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/folder_actions.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"

namespace ahoi::control::folder_actions {
namespace {

using Store = tab_tree::TabTreeStore;
using tab_actions::Fail;
using tab_actions::InvalidParams;
using tab_actions::MapStoreResult;
using tab_actions::Ok;
using tab_actions::ReadOptionalUuid;
using tab_actions::ReadRequiredUuid;
using tab_actions::TreeDrop;

std::optional<ControlResult> ReadTitle(const ControlParams& params,
                                       std::u16string* title) {
  const std::string* text = params.FindString("title");
  if (!text || !base::IsStringUTF8(*text)) {
    return InvalidParams("title must be a UTF-8 string");
  }
  std::u16string parsed = base::UTF8ToUTF16(*text);
  base::TrimWhitespace(parsed, base::TRIM_ALL, &parsed);
  if (parsed.empty() || parsed.size() > kMaxFolderTitleChars) {
    return InvalidParams("title must have 1 to 120 characters");
  }
  for (char16_t c : parsed) {
    if (c < 0x20 || c == 0x7f) {
      return InvalidParams("title must not contain control characters");
    }
  }
  *title = std::move(parsed);
  return std::nullopt;
}

// A live row of the store, or the protocol error.
std::optional<ControlResult> ReadNode(Store* store,
                                      const base::Uuid& id,
                                      std::string_view what,
                                      tab_tree::TreeNode* node) {
  const Store::Result result = store->GetNode(id, node);
  if (result == Store::Result::kNotFound ||
      (result == Store::Result::kOk && node->tombstone)) {
    return Fail(ErrorCode::kNotFound, std::string(what) + " was not found");
  }
  return MapStoreResult(result, what);
}

std::optional<ControlResult> ReadFolder(Store* store,
                                        const ControlParams& params,
                                        std::string_view key,
                                        tab_tree::TreeNode* folder) {
  base::Uuid id;
  if (auto error = ReadRequiredUuid(params, key, &id)) {
    return error;
  }
  if (auto error = ReadNode(store, id, key, folder)) {
    return error;
  }
  if (folder->type != tab_tree::TreeNodeType::kFolder) {
    return InvalidParams(std::string(key) + " is not a folder");
  }
  return std::nullopt;
}

}  // namespace

ControlResult Create(Store* store, const ControlParams& params, base::Time now) {
  base::Uuid workspace_id;
  if (auto error = ReadRequiredUuid(params, "workspaceId", &workspace_id)) {
    return std::move(*error);
  }
  std::u16string title;
  if (auto error = ReadTitle(params, &title)) {
    return std::move(*error);
  }
  std::optional<base::Uuid> parent_id;
  if (auto error = ReadOptionalUuid(params, "parentFolderId", &parent_id)) {
    return std::move(*error);
  }
  tab_tree::Workspace workspace;
  const Store::Result found = store->GetWorkspace(workspace_id, &workspace);
  if (found == Store::Result::kNotFound ||
      (found == Store::Result::kOk && workspace.tombstone)) {
    return Fail(ErrorCode::kNotFound, "workspaceId was not found");
  }
  if (auto error = MapStoreResult(found, "the workspace")) {
    return std::move(*error);
  }
  if (parent_id) {
    tab_tree::TreeNode parent;
    if (auto error = ReadNode(store, *parent_id, "parentFolderId", &parent)) {
      return std::move(*error);
    }
    if (parent.type != tab_tree::TreeNodeType::kFolder) {
      return InvalidParams("parentFolderId is not a folder");
    }
    if (parent.workspace_id != workspace_id) {
      return InvalidParams("parentFolderId belongs to another workspace");
    }
  }
  base::Uuid folder_id;
  if (auto error = tab_actions::CreateTreeFolder(
          store, workspace_id, parent_id, std::move(title), now, &folder_id)) {
    return std::move(*error);
  }
  return tab_actions::OkWith("folderId", folder_id.AsLowercaseString());
}

ControlResult Rename(Store* store, const ControlParams& params, base::Time now) {
  tab_tree::TreeNode folder;
  if (auto error = ReadFolder(store, params, "folderId", &folder)) {
    return std::move(*error);
  }
  std::u16string title;
  if (auto error = ReadTitle(params, &title)) {
    return std::move(*error);
  }
  if (auto error = MapStoreResult(
          store->RenameNode(folder.id, std::move(title), now), "the folder")) {
    return std::move(*error);
  }
  return Ok();
}

ControlResult Move(Store* store, const ControlParams& params, base::Time now) {
  tab_tree::TreeNode folder;
  if (auto error = ReadFolder(store, params, "folderId", &folder)) {
    return std::move(*error);
  }
  constexpr const char* kTargets[] = {"intoFolderId", "beforeNodeId",
                                      "afterNodeId"};
  int given = params.contains("toRoot") ? 1 : 0;
  for (const char* key : kTargets) {
    given += params.contains(key) ? 1 : 0;
  }
  if (given != 1) {
    return InvalidParams(
        "exactly one of intoFolderId, beforeNodeId, afterNodeId and toRoot is "
        "required");
  }
  std::optional<base::Uuid> target_id;
  TreeDrop position = TreeDrop::kInside;
  if (params.contains("toRoot")) {
    if (params.FindBool("toRoot") != true) {
      return InvalidParams("toRoot must be true");
    }
  } else {
    for (const char* key : kTargets) {
      if (!params.contains(key)) {
        continue;
      }
      base::Uuid id;
      if (auto error = ReadRequiredUuid(params, key, &id)) {
        return std::move(*error);
      }
      tab_tree::TreeNode destination;
      if (auto error = ReadNode(store, id, key, &destination)) {
        return std::move(*error);
      }
      if (destination.workspace_id != folder.workspace_id) {
        // Moving rows across workspaces also re-homes their website sessions,
        // which only the sidebar's grouped drop does.
        return Fail(ErrorCode::kUnsupported,
                    "moving a folder into another workspace needs the sidebar");
      }
      target_id = destination.id;
      position = std::string_view(key) == "intoFolderId"   ? TreeDrop::kInside
                 : std::string_view(key) == "beforeNodeId" ? TreeDrop::kBefore
                                                           : TreeDrop::kAfter;
    }
  }
  if (auto error = tab_actions::DropTreeNode(store, folder.id,
                                             folder.workspace_id, target_id,
                                             position, now)) {
    return std::move(*error);
  }
  return Ok();
}

ControlResult Dissolve(Store* store,
                       const ControlParams& params,
                       base::Time now) {
  tab_tree::TreeNode folder;
  if (auto error = ReadFolder(store, params, "folderId", &folder)) {
    return std::move(*error);
  }
  std::vector<tab_tree::TreeNode> children;
  if (auto error = MapStoreResult(
          store->GetChildren(folder.workspace_id, folder.id, &children),
          "the folder")) {
    return std::move(*error);
  }
  // Each child lands directly before the folder, so their order survives.
  int moved = 0;
  for (const tab_tree::TreeNode& child : children) {
    if (child.tombstone) {
      continue;
    }
    if (auto error =
            tab_actions::DropTreeNode(store, child.id, folder.workspace_id,
                                      folder.id, TreeDrop::kBefore, now)) {
      // The rows moved so far stay valid tree rows; the caller learns how far
      // the dissolve got and can repeat it.
      error->error_message += " (after moving " + base::NumberToString(moved) +
                        " of the folder's rows)";
      return std::move(*error);
    }
    ++moved;
  }
  if (auto error =
          MapStoreResult(store->DeleteNode(folder.id, now), "the folder")) {
    return std::move(*error);
  }
  ControlResult result = Ok();
  result.value.Set("moved", moved);
  return result;
}

ControlResult Delete(Store* store, const ControlParams& params, base::Time now) {
  tab_tree::TreeNode folder;
  if (auto error = ReadFolder(store, params, "folderId", &folder)) {
    return std::move(*error);
  }
  if (auto error = tab_actions::ReadConfirm(params)) {
    return std::move(*error);
  }
  if (auto error =
          MapStoreResult(store->DeleteNode(folder.id, now), "the folder")) {
    return std::move(*error);
  }
  return Ok();
}

ControlResult RunOnBridge(FolderTool tool,
                          SessionBridge* bridge,
                          const ControlParams& params) {
  if (auto error = tab_actions::RequireReadyBridge(bridge)) {
    return std::move(*error);
  }
  return tool(bridge->tab_tree_store(), params, base::Time::Now());
}

}  // namespace ahoi::control::folder_actions
