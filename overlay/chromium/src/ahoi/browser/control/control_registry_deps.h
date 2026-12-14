// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEPS_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEPS_H_

#include "base/memory/raw_ptr.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi {
class SessionBridge;
class WorkspaceService;
}  // namespace ahoi

namespace ahoi::control {

class ControlServer;

// The services one dispatch table is built from. Handlers resolve them per
// call, so the table holds pointers only.
struct Deps {
  raw_ptr<Profile> profile;
  raw_ptr<BrowserWindowInterface> browser;
  raw_ptr<SessionBridge> session_bridge;
  raw_ptr<WorkspaceService> workspace_service;
  raw_ptr<ControlServer> server;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_DEPS_H_
