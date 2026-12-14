// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_MAC_TESTING_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_MAC_TESTING_H_

#import <AppKit/AppKit.h>

#include "ahoi/browser/media_handoff/media_handoff.h"

namespace ahoi::media_handoff {

using ApplicationQuery = NSArray<NSURL*>* (^)(NSURL* page);
using OpenCompletion = void (^)(NSRunningApplication* running, NSError* error);
using ApplicationOpen = void (^)(NSArray<NSURL*>* pages,
                                NSURL* application,
                                NSWorkspaceOpenConfiguration* configuration,
                                OpenCompletion completion);

// Exercises the same native chooser, validation and feedback as production.
// Only its two OS effects are supplied per invocation; no process-wide override,
// LaunchServices registration or installed application mutation is needed.
bool ShowBrowserChooserForTesting(gfx::NativeWindow parent,
                                  const GURL& url,
                                  bool off_the_record,
                                  ApplicationQuery query,
                                  ApplicationOpen open);

using SafariOpen = void (^)(const GURL& page);

// The private-window warning of HandOffToSafari with its Safari open supplied
// per invocation. False when no sheet is shown (hidden parent, a sheet already
// attached, or an address that is not http(s)).
bool ShowPrivateSafariWarningForTesting(gfx::NativeWindow parent,
                                        const GURL& url,
                                        SafariOpen open);

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_MAC_TESTING_H_
