// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_REMOTE_DOWNLOAD_CONFIRMATION_H_
#define AHOI_BROWSER_SESSION_REMOTE_DOWNLOAD_CONFIRMATION_H_

#include "base/functional/callback_forward.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace ahoi::session {

// Shows the regular-profile, window-modal consent surface. The callback is
// always called exactly once; a closed or unavailable dialog rejects.
void ShowRemoteDownloadConfirmation(
    BrowserWindowInterface* browser,
    const GURL& url,
    base::OnceCallback<void(bool)> completion);

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_REMOTE_DOWNLOAD_CONFIRMATION_H_
