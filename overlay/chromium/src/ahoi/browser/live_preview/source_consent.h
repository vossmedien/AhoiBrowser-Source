// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_SOURCE_CONSENT_H_
#define AHOI_BROWSER_LIVE_PREVIEW_SOURCE_CONSENT_H_

#include <memory>
#include <string>

#include "ahoi/browser/live_preview/source_session.h"
#include "base/functional/callback_forward.h"

namespace content {
class WebContents;
}

namespace ahoi::live_preview {

// Asks at the window of `contents` whether `device_name` may see the tab.
// `answer` runs once and later; closing the question declines. Destroying the
// holder closes the question.
std::unique_ptr<Holder> AskToShowTab(content::WebContents* contents,
                                     const std::u16string& device_name,
                                     base::OnceCallback<void(bool)> answer);

// A bar in the shown tab that names the device and ends the preview. Null when
// the tab cannot show one.
std::unique_ptr<Holder> ShowTabIsShown(content::WebContents* contents,
                                       const std::u16string& device_name,
                                       base::OnceClosure on_stop);

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_SOURCE_CONSENT_H_
