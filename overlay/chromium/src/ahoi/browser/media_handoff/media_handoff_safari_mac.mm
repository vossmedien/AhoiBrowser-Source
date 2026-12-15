// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff.h"
#include "ahoi/browser/media_handoff/media_handoff_mac_testing.h"

#import <AppKit/AppKit.h>

#include "base/check.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/sys_string_conversions.h"

namespace ahoi::media_handoff {
namespace {

NSString* const kSafariBundleIdentifier = @"com.apple.Safari";

NSString* Text(NSString* de, NSString* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

NSURL* SafariApplication() {
  return [NSWorkspace.sharedWorkspace
      URLForApplicationWithBundleIdentifier:kSafariBundleIdentifier];
}

// A private window warns before the private session is left; `open` runs
// only for the sheet's confirmation.
bool ShowPrivateSafariWarning(gfx::NativeWindow parent,
                              const GURL& url,
                              SafariOpen open) {
  CHECK(NSThread.isMainThread);
  NSWindow* window = parent.GetNativeNSWindow();
  if (!window.isVisible || window.attachedSheet || !SanitizePageURL(url)) {
    return false;
  }
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText =
      Text(@"Private Sitzung verlassen?", @"Leave the private session?");
  alert.informativeText = Text(
      @"Du verlässt die private Ahoi-Sitzung. Die Ziel-App verwendet ihre "
      @"eigene, möglicherweise nicht private Sitzung. Nur die Seitenadresse "
      @"wird übergeben.",
      @"You are leaving Ahoi's private session. The target app uses its own, "
      @"possibly non-private session. Only the page address is shared.");
  // The confirmation must be a deliberate choice in this sheet (#52): its
  // title differs from the notice's "In Safari öffnen", so a repeated or late
  // press of the notice button cannot land on it, and it has no Return key
  // equivalent, so a stray or repeated Return cannot leave the session.
  NSButton* leave =
      [alert addButtonWithTitle:Text(@"Safari trotzdem öffnen",
                                     @"Open Safari Anyway")];
  leave.keyEquivalent = @"";
  NSButton* cancel = [alert addButtonWithTitle:Text(@"Abbrechen", @"Cancel")];
  cancel.keyEquivalent = @"\033";
  // With full keyboard access the focused button answers Space: let that be
  // the safe choice too.
  alert.window.initialFirstResponder = cancel;
  // Capture the address only; the tab may be gone when the user answers.
  const GURL page = url;
  SafariOpen confirmed = [open copy];
  [alert beginSheetModalForWindow:window
                completionHandler:^(NSModalResponse response) {
                  if (response == NSAlertFirstButtonReturn) {
                    confirmed(page);
                  }
                }];
  return true;
}

}  // namespace

bool OpenInSafari(const GURL& url) {
  CHECK(NSThread.isMainThread);
  const std::optional<GURL> safe_url = SanitizePageURL(url);
  NSURL* safari = SafariApplication();
  if (!safe_url || !safari) {
    return false;
  }
  NSURL* page = [NSURL URLWithString:base::SysUTF8ToNSString(safe_url->spec())];
  if (!page) {
    return false;
  }
  // Only the address crosses over; Safari uses its own sign-in and session.
  [NSWorkspace.sharedWorkspace openURLs:@[ page ]
                   withApplicationAtURL:safari
                          configuration:NSWorkspaceOpenConfiguration.configuration
                      completionHandler:nil];
  return true;
}

void HandOffToSafari(gfx::NativeWindow parent,
                     const GURL& url,
                     bool off_the_record) {
  CHECK(NSThread.isMainThread);
  if (!SanitizePageURL(url)) {
    return;
  }
  if (!SafariApplication()) {
    ShowBrowserChooser(parent, url, off_the_record);
    return;
  }
  if (!off_the_record) {
    OpenInSafari(url);
    return;
  }
  ShowPrivateSafariWarning(parent, url, ^(const GURL& page) {
    OpenInSafari(page);
  });
}

bool ShowPrivateSafariWarningForTesting(gfx::NativeWindow parent,
                                        const GURL& url,
                                        SafariOpen open) {
  CHECK(open);
  return ShowPrivateSafariWarning(parent, url, open);
}

}  // namespace ahoi::media_handoff
