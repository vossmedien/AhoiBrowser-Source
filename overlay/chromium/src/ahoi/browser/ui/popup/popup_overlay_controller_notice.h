// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_NOTICE_H_
#define AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_NOTICE_H_

#include "ahoi/browser/popup/popup_types.h"
#include "chrome/grit/generated_resources.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::popup_ui {

// The fallback notice names the place the contents actually continue in: a
// Peek returns as a tab of its Workspace, and only a popup window (or a Peek
// whose Workspace could not be selected) is announced as a separate window.
inline int FallbackNoticeMessageId(popup::PopupFallbackReason reason,
                                   WindowOpenDisposition disposition) {
  if (disposition != WindowOpenDisposition::kNewPopup) {
    return IDS_AHOI_POPUP_FALLBACK_TAB;
  }
  switch (reason) {
    case popup::PopupFallbackReason::kSensitiveAuthenticationFlow:
      return IDS_AHOI_POPUP_FALLBACK_AUTH;
    case popup::PopupFallbackReason::kPaymentFlow:
      return IDS_AHOI_POPUP_FALLBACK_PAYMENT;
    case popup::PopupFallbackReason::kPasskeyFlow:
      return IDS_AHOI_POPUP_FALLBACK_PASSKEY;
    case popup::PopupFallbackReason::kFullscreenRequest:
      return IDS_AHOI_POPUP_FALLBACK_FULLSCREEN;
    case popup::PopupFallbackReason::kUnsupportedNavigation:
    case popup::PopupFallbackReason::kOpenerClosed:
      return IDS_AHOI_POPUP_FALLBACK_SEPARATE_WINDOW;
  }
  return IDS_AHOI_POPUP_FALLBACK_SEPARATE_WINDOW;
}

}  // namespace ahoi::popup_ui

#endif  // AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_NOTICE_H_
