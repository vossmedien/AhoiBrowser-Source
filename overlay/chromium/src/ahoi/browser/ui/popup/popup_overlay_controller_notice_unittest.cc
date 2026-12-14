// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/popup/popup_overlay_controller_notice.h"

#include "ahoi/browser/popup/popup_types.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::popup_ui {

namespace {

constexpr popup::PopupFallbackReason kAllReasons[] = {
    popup::PopupFallbackReason::kSensitiveAuthenticationFlow,
    popup::PopupFallbackReason::kPaymentFlow,
    popup::PopupFallbackReason::kPasskeyFlow,
    popup::PopupFallbackReason::kFullscreenRequest,
    popup::PopupFallbackReason::kUnsupportedNavigation,
    popup::PopupFallbackReason::kOpenerClosed,
};

}  // namespace

// A Peek returns as a foreground tab of its Workspace; no reason may announce
// a separate window for it.
TEST(PopupOverlayControllerNoticeTest, PeekTabFallbackNamesTab) {
  for (const popup::PopupFallbackReason reason : kAllReasons) {
    EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_TAB,
              FallbackNoticeMessageId(
                  reason, WindowOpenDisposition::kNewForegroundTab))
        << static_cast<int>(reason);
  }
}

// Popups, and a Peek whose Workspace could not be selected, really continue
// in a window and keep the reason-specific window notice.
TEST(PopupOverlayControllerNoticeTest, PopupWindowFallbackNamesWindow) {
  const WindowOpenDisposition window = WindowOpenDisposition::kNewPopup;
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_AUTH,
            FallbackNoticeMessageId(
                popup::PopupFallbackReason::kSensitiveAuthenticationFlow,
                window));
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_PAYMENT,
            FallbackNoticeMessageId(popup::PopupFallbackReason::kPaymentFlow,
                                    window));
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_PASSKEY,
            FallbackNoticeMessageId(popup::PopupFallbackReason::kPasskeyFlow,
                                    window));
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_FULLSCREEN,
            FallbackNoticeMessageId(
                popup::PopupFallbackReason::kFullscreenRequest, window));
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_SEPARATE_WINDOW,
            FallbackNoticeMessageId(
                popup::PopupFallbackReason::kUnsupportedNavigation, window));
  EXPECT_EQ(IDS_AHOI_POPUP_FALLBACK_SEPARATE_WINDOW,
            FallbackNoticeMessageId(popup::PopupFallbackReason::kOpenerClosed,
                                    window));
}

}  // namespace ahoi::popup_ui
