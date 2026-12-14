// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_COOKIE_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_COOKIE_ACTIONS_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

namespace content {
class WebContents;
}  // namespace content

class Profile;

namespace ahoi::control::cookie_actions {

// `devtools.cookies` (schema `read_content`): the cookie METADATA of the
// profile, never a value. Cookie access is asynchronous (CookieManager mojo
// callback), so the answer is delivered through `done`.
void DeveloperCookies(Profile* profile,
                      content::WebContents* contents,
                      const ControlParams& params,
                      DeferredCompletion done);

}  // namespace ahoi::control::cookie_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_COOKIE_ACTIONS_H_
