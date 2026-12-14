// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_READ_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_READ_ACTIONS_H_

#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "base/uuid.h"
#include "base/values.h"

class BrowserWindowInterface;
class Profile;
class TabStripModel;

namespace ahoi {

class SessionBridge;

}  // namespace ahoi

namespace ahoi::control {

// The read half of the Ahoi Control Protocol (schemas/control-tools.json,
// AC-07 … AC-12): app.info, app.screenshot, window.list, workspace.list,
// tab.list and tree.snapshot.
//
// Every function is a synchronous UI-thread read of existing authorities only:
// BrowserWindowInterface/TabStripModel for native windows and tabs,
// SessionBridge for the workspace binding, stable ids and the durable tree,
// WorkspaceService for workspace order and TabTreeStore for node rows. Nothing
// here caches, mirrors or writes state, and a failed call leaves the browser
// unchanged.
//
// Scope is not decided here. `window.list` reports private windows and the
// server drops them for a token without `read_private` (AC-07); likewise the
// server applies the optional `workspaceId` filter of `tab.list`, because the
// handler signatures carry no scope and no request parameters. `revision` and
// `connectedClients` are server state, so AppInfo only fills the documented
// placeholders for them.

// `app.info`: product, Chromium and protocol version, profile path, update
// channel and whether the control surface is enabled.
ControlResult AppInfo(Profile* profile);

// `app.screenshot`: PNG of the window's own Views tree as base64 plus the
// raster's dimensions. Composited child layers — a page's WebContents or an
// embedded native surface — are not part of that recording, which is the one
// capture path available synchronously and without screen-recording
// permission. `page.screenshot` (WP-07) covers page content.
ControlResult AppScreenshot(BrowserWindowInterface* browser,
                            const ControlParams& params);

// `window.list`: every open browser window with geometry, active workspace and
// privacy/focus flags.
ControlResult WindowList();

// `workspace.list`: the window's workspaces in sidebar order.
ControlResult WorkspaceList(SessionBridge* bridge,
                            BrowserWindowInterface* browser);

// `tab.list`: the window's tabs in TabStripModel order, each with its tree id,
// workspace binding and split membership.
ControlResult TabList(TabStripModel* model,
                      SessionBridge* bridge,
                      BrowserWindowInterface* browser);

// `tree.snapshot`: the durable page tree of every workspace of `browser`.
ControlResult TreeSnapshot(SessionBridge* bridge,
                           BrowserWindowInterface* browser);

// Resolves the id that `window.list` publishes for a window, so the mutation
// tools never invent a second window identity. Returns null when no such window
// is open.
BrowserWindowInterface* FindWindowById(std::string_view window_id);

// The reverse: the id `window.list` publishes for `browser`, which must not be
// null.
std::string WindowIdFor(BrowserWindowInterface* browser);

// Nested node list for one workspace, built from a flat TabTreeStore snapshot.
// Tombstoned rows and rows of other workspaces are dropped, siblings follow
// TabTreeStore's `ORDER BY sort_key,id`, and a row whose parent is missing
// stays visible at the workspace root instead of disappearing (a cycle in
// damaged data is treated the same way). Pure and exposed so the read actions
// stay testable without a Browser.
base::ListValue BuildNodeTree(const std::vector<tab_tree::TreeNode>& nodes,
                              const base::Uuid& workspace_id);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_READ_ACTIONS_H_
