// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_H_

#include <vector>

#include "ahoi/browser/control/control_server.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi {

class SessionBridge;
class WorkspaceService;

}  // namespace ahoi

namespace ahoi::control {

// The complete ACP/1 dispatch table of one profile: exactly one MethodSpec per
// tool of schemas/control-tools.json, except `session.hello`, which the server
// implements itself (ControlServer::SetMethods() rejects it).
//
// The published scope and mutation flag of every entry come from that schema;
// where this table and the schema disagree, the schema wins. Tools without a
// handler in this build are still registered, so a client sees `unsupported`
// with a precise reason instead of `method_not_found` or a crash. The stub list
// is documented in the .cc next to each entry.
//
// Two kinds of server-owned state are completed here, because the handlers must
// not own it: the profile revision and connection count of `app.info`, and the
// optional `workspaceId` filter of `tab.list`. `window.list` drops private
// windows unless the calling token carries `read_private`.
//
// Identity and lifetime:
//  * `profile` must outlive the table. ControlService owns the table for as
//    long as its profile lives.
//  * `browser`, `session_bridge` and `workspace_service` are optional hints for
//    calls that do not name a window themselves. Pass null (the production
//    path) to resolve them per call from the profile; a pre-resolved pointer
//    must outlive the table. A window that closed after the table was built is
//    detected by pointer identity against the live collection, never
//    dereferenced.
//  * `server` supplies revision and connection count. It may be null, and is
//    the owner of the returned table, so it must outlive it.
std::vector<MethodSpec> BuildMethodTable(Profile* profile,
                                         BrowserWindowInterface* browser,
                                         SessionBridge* session_bridge,
                                         WorkspaceService* workspace_service,
                                         ControlServer* server);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_H_
