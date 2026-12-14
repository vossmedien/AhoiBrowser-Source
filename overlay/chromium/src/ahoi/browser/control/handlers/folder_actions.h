// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_FOLDER_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_FOLDER_ACTIONS_H_

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "base/time/time.h"

namespace ahoi {
class SessionBridge;
}  // namespace ahoi

namespace ahoi::tab_tree {
class TabTreeStore;
}  // namespace ahoi::tab_tree

namespace ahoi::control::folder_actions {

// Z7, A05/C29: sidebar folders through the control surface.
//
// Creating and moving go through the sidebar's own tree controller (via
// tab_actions::CreateTreeFolder and DropTreeNode, the one file the layer check
// allows to reach it), renaming and deleting straight through the tree store
// the controller calls as well, so a folder made here is the same row a person
// makes and lands in the same undo history. The functions take
// the tree store, not the bridge, so the path rules are testable on an
// in-memory store:
//   - only live folders are renamed, moved, dissolved or deleted;
//   - a destination must be a live folder (or a sibling row) of the same
//     workspace; moving across workspaces re-homes website sessions, which
//     only the sidebar does, and answers `unsupported`;
//   - a folder never moves into itself or its own descendants (`conflict`);
//   - `folder.delete` removes the saved pages inside it as well and therefore
//     needs `confirm: true` and the `manage` scope (registry).
// Titles are 1 .. 120 characters after trimming, without control characters.

inline constexpr size_t kMaxFolderTitleChars = 120;

// `folder.create`. Params: `workspaceId`, `title`, optional `parentFolderId`.
// Result: {"ok": true, "folderId"}.
ControlResult Create(tab_tree::TabTreeStore* store,
                     const ControlParams& params,
                     base::Time now);

// `folder.rename`. Params: `folderId`, `title`. Result: {"ok": true}.
ControlResult Rename(tab_tree::TabTreeStore* store,
                     const ControlParams& params,
                     base::Time now);

// `folder.move`. Params: `folderId` plus exactly one destination:
// `intoFolderId` (last child of that folder), `beforeNodeId` / `afterNodeId`
// (next to that row), or `toRoot: true` (last root of its workspace).
// Result: {"ok": true}.
ControlResult Move(tab_tree::TabTreeStore* store,
                   const ControlParams& params,
                   base::Time now);

// `folder.dissolve`. Params: `folderId`. Moves every child to the folder's
// place, in order, then removes the now empty folder. Nothing is closed or
// deleted. Result: {"ok": true, "moved": <int>}.
ControlResult Dissolve(tab_tree::TabTreeStore* store,
                       const ControlParams& params,
                       base::Time now);

// `folder.delete`. Params: `folderId`, `confirm: true`. Removes the folder
// and the saved pages inside it, like the sidebar's "Delete" item.
// Result: {"ok": true}.
ControlResult Delete(tab_tree::TabTreeStore* store,
                     const ControlParams& params,
                     base::Time now);

// Registry adapters: resolve the loaded tree of the profile, then run the
// matching function above with the current time.
using FolderTool = ControlResult (*)(tab_tree::TabTreeStore*,
                                     const ControlParams&,
                                     base::Time);
ControlResult RunOnBridge(FolderTool tool,
                          SessionBridge* bridge,
                          const ControlParams& params);

}  // namespace ahoi::control::folder_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_FOLDER_ACTIONS_H_
