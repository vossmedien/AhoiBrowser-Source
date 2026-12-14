// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_MAC_H_
#define AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_MAC_H_

#include "ahoi/browser/navigation/link_routing_dispatch.h"

#if defined(__OBJC__)
@class NSString;
@class NSUserActivity;
#else
class NSString;
class NSUserActivity;
#endif

namespace ahoi::handoff {

// Called from -[AppController application:willContinueUserActivityWithType:]
// and -application:continueUserActivity:restorationHandler: (patch 0281).

// True for the tab activity Ahoi Mobile advertises (#69 K4/K5).
bool IsTabActivityType(NSString* activity_type);

// Opens the iPhone's tab as a new normal foreground tab of the main Profile
// (handoff_activity.h for the rules, ahoi::navigation::OpenHandoffUrl for the
// window). Returns false when `activity` is not Ahoi's tab activity or carries
// no valid web URL; `fallback` gets the URL when no Ahoi window could open it.
bool ContinueTabActivity(NSUserActivity* activity,
                         navigation::ExternalUrlFallback fallback);

}  // namespace ahoi::handoff

#endif  // AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_MAC_H_
