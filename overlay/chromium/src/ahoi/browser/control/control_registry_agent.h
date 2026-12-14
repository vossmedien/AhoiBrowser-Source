// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_AGENT_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_AGENT_H_

#include <vector>

#include "ahoi/browser/control/control_registry_deps.h"
#include "ahoi/browser/control/control_server.h"

namespace ahoi::control {

// P12 and Z7: the tools that let a local agent work with fewer calls —
// `page.snapshot` with element references, the input tools with their change
// report, frames, the console recorder, the pointer tools and the folder
// tools. Appended to the method table by BuildMethodTable(). `page.click`,
// `page.type`, `page.key`, `page.content` and `page.evaluate` are registered
// here too, in their frame- and report-aware forms, so every method keeps
// exactly one registration.
void AppendAgentTools(std::vector<MethodSpec>& methods, Deps deps);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_AGENT_H_
