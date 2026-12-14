// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_DEVTOOLS_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_DEVTOOLS_ACTIONS_H_

#include "ahoi/browser/control/control_types.h"

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control::devtools_actions {

// WP-12 of docs/design/2026-10-29-mcp-control-surface.md: DevTools, Developer
// Toolkit header rules and HTTP authentication as UI-free free functions.
//
// Tab-addressed tools take the resolved content::WebContents*, exactly like
// page_actions: the registry owns the tab-id lookup (read_actions/tab_actions
// publish it), so no second tab identity is introduced here.
//
// Revision and scope are server state (AC-06, AC-11) and never appear here.

// `devtools.open {tabId}` -> `{ok}`. Uses DevToolsWindow::OpenDevToolsWindow(),
// the same path as the menu, so the DeveloperToolsAvailability policy stays
// Chromium's.
ControlResult OpenDevTools(content::WebContents* contents,
                           const ControlParams& params);

// `devtools.header_rules {tabId?, rules?}` -> `{rules}`.
//
// The Developer Toolkit stores request/response header rules per origin, so a
// rule set is addressed through the tab's committed origin and `pattern` carries
// that origin. Without `rules` the action reads (one tab, or every stored origin
// when `contents` is null); with `rules` it replaces that origin's rule set and
// requires a tab.
//
// Values of Keychain-backed rules never leave the process: they are returned as
// an empty string with `"secretRef": true`, and a replace is rejected with
// `conflict` while such rules exist. Header values are accepted on write and
// never echoed beyond the stored form.
ControlResult DeveloperHeaderRules(Profile* profile,
                                   content::WebContents* contents,
                                   const ControlParams& params);

// `devtools.cookies {tabId?, url?, includeValues?}` -> `unsupported`.
//
// `http_auth.list` -> `{credentials:[{id, realm, username, hasSecret, ...}]}`.
// Metadata only: HttpAuthCredentialService::GetMetadataSnapshot() never contains
// a password.
ControlResult ListHttpAuthCredentials(Profile* profile,
                                      const ControlParams& params);

// `http_auth.add {realm, username, secretRef}` -> `unsupported`.
//
// The product has exactly one credential write path,
// HttpAuthCredentialService::RecordSuccessfulAuthentication(), which requires a
// challenge the network layer confirmed. A control call that stored a secret for
// an arbitrary realm would bypass that rule, and the schema's `secretRef` is not
// a Keychain reference the product could resolve.
ControlResult AddHttpAuthCredential(Profile* profile,
                                    const ControlParams& params);

// `http_auth.remove {realm, username}` -> `{ok}`. Deletes through
// HttpAuthCredentialService::DeleteCredential(); the PasswordStore deletion runs
// on its own sequence, so the metadata row disappears once the store confirms.
ControlResult RemoveHttpAuthCredential(Profile* profile,
                                       const ControlParams& params);

}  // namespace ahoi::control::devtools_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_DEVTOOLS_ACTIONS_H_
