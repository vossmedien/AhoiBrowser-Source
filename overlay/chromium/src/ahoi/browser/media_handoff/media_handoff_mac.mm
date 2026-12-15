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

NSString* Text(NSString* de, NSString* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

NSURL* CanonicalURL(NSURL* url) {
  return url.URLByResolvingSymlinksInPath.URLByStandardizingPath;
}

NSArray<NSURL*>* BrowserApplications(NSURL* page, ApplicationQuery query) {
  NSMutableArray<NSURL*>* result = [NSMutableArray array];
  NSMutableSet<NSString*>* identifiers = [NSMutableSet set];
  NSMutableSet<NSURL*>* paths = [NSMutableSet set];
  NSBundle* own_bundle = NSBundle.mainBundle;
  for (NSURL* candidate in query(page)) {
    NSURL* app = CanonicalURL(candidate);
    NSBundle* bundle = [NSBundle bundleWithURL:app];
    NSString* identifier = bundle.bundleIdentifier;
    if (!app.isFileURL || !identifier.length ||
        !bundle.executableURL.path.length ||
        ![NSFileManager.defaultManager
            isExecutableFileAtPath:bundle.executableURL.path] ||
        [app isEqual:CanonicalURL(own_bundle.bundleURL)] ||
        [identifier isEqualToString:own_bundle.bundleIdentifier] ||
        [identifier isEqualToString:@"app.ahoibrowser.AhoiBrowser"] ||
        [identifiers containsObject:identifier] || [paths containsObject:app]) {
      continue;
    }
    [identifiers addObject:identifier];
    [paths addObject:app];
    [result addObject:app];
  }
  return result;
}

void ShowStatus(NSWindow* parent, NSString* message, NSString* detail) {
  if (!parent.isVisible) {
    return;
  }
  NSAlert* status = [[NSAlert alloc] init];
  status.messageText = message;
  status.informativeText = detail;
  [status addButtonWithTitle:Text(@"Schließen", @"Close")];
  // AppKit queues this behind any current sheet, including the chooser whose
  // completion is still running. Never silently drop an asynchronous failure.
  [status beginSheetModalForWindow:parent completionHandler:nil];
}

bool ShowBrowserChooserImpl(gfx::NativeWindow parent,
                            const GURL& url,
                            bool off_the_record,
                            ApplicationQuery query,
                            ApplicationOpen open) {
  CHECK(NSThread.isMainThread);
  NSWindow* window = parent.GetNativeNSWindow();
  const std::optional<GURL> safe_url = SanitizePageURL(url);
  if (!window.isVisible || window.attachedSheet || !safe_url) {
    return false;
  }
  NSURL* page = [NSURL URLWithString:base::SysUTF8ToNSString(safe_url->spec())];
  if (!page) {
    return false;
  }
  NSArray<NSURL*>* applications = BrowserApplications(page, query);
  if (!applications.count) {
    ShowStatus(window, Text(@"Kein anderer Browser verfügbar",
                            @"No other browser available"),
               Text(@"macOS meldet keine andere installierte App für diese "
                    @"Seite. Die Seite bleibt in Ahoi geöffnet.",
                    @"macOS reports no other installed app for this page. "
                    @"The page stays open in Ahoi."));
    return true;
  }

  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = Text(@"In anderem Browser öffnen …",
                           @"Open in another browser…");
  NSString* boundary = Text(
      @"Nur die Seitenadresse wird übergeben. Anmeldung und Wiedergabeposition "
      @"werden nicht übertragen. Wiedergabe, Auflösung und Bild-in-Bild hängen "
      @"vom Zielbrowser und Dienst ab. Die Seite bleibt in Ahoi geöffnet.",
      @"Only the page address is shared. Sign-in and playback position are not "
      @"transferred. Playback, resolution and picture-in-picture depend on the "
      @"target browser and service. The page stays open in Ahoi.");
  if (off_the_record) {
    boundary = [Text(@"Du verlässt die private Ahoi-Sitzung. Die Ziel-App "
                      @"verwendet ihre eigene, möglicherweise nicht private "
                      @"Sitzung.\n\n",
                      @"You are leaving Ahoi's private session. The target app "
                      @"uses its own, possibly non-private session.\n\n")
        stringByAppendingString:boundary];
  }
  alert.informativeText = boundary;
  NSButton* open_button =
      [alert addButtonWithTitle:Text(@"Extern öffnen", @"Open externally")];
  NSButton* cancel_button =
      [alert addButtonWithTitle:Text(@"Abbrechen", @"Cancel")];
  if (off_the_record) {
    // Leaving the private session needs a deliberate click (#52); the Return
    // that ran the command, or its key repeat, must not confirm it.
    open_button.keyEquivalent = @"";
    cancel_button.keyEquivalent = @"\033";
    // Space on the focused button (full keyboard access) cancels as well.
    alert.window.initialFirstResponder = cancel_button;
  }

  NSPopUpButton* chooser =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 360, 28)];
  chooser.accessibilityLabel = Text(@"Zielbrowser", @"Target browser");
  for (NSURL* application in applications) {
    NSString* name = [NSFileManager.defaultManager
        displayNameAtPath:application.path];
    // Paths disambiguate separate browser channels with the same display name.
    [chooser addItemWithTitle:[NSString stringWithFormat:@"%@ — %@", name,
                                                        application.path]];
  }
  alert.accessoryView = chooser;
  __weak NSWindow* weak_window = window;
  [alert beginSheetModalForWindow:window
               completionHandler:^(NSModalResponse response) {
                 NSWindow* source = weak_window;
                 if (response != NSAlertFirstButtonReturn || !source.isVisible) {
                   return;
                 }
                 const NSInteger index = chooser.indexOfSelectedItem;
                 if (index < 0 ||
                     static_cast<NSUInteger>(index) >= applications.count) {
                   return;
                 }
                 NSURL* application = applications[index];
                 // Re-query after the choice: removal while the sheet is open
                 // must not fall back to the system default (possibly Ahoi).
                 NSArray<NSURL*>* current_applications =
                     BrowserApplications(page, query);
                 if (![current_applications containsObject:application]) {
                   ShowStatus(source, Text(@"Zielbrowser nicht mehr verfügbar",
                                            @"Target browser is unavailable"),
                              Text(@"Bitte die Aktion erneut öffnen und einen "
                                   @"verfügbaren Browser wählen.",
                                   @"Open the action again and choose an "
                                   @"available browser."));
                   return;
                 }
                 NSString* name = [NSFileManager.defaultManager
                     displayNameAtPath:application.path];
                 NSWorkspaceOpenConfiguration* configuration =
                     NSWorkspaceOpenConfiguration.configuration;
                 // The default may substitute a running copy at another path.
                 // Honor the exact installation the user selected instead.
                 configuration.allowsRunningApplicationSubstitution = NO;
                 open(@[ page ], application, configuration,
                      ^(NSRunningApplication* running, NSError* error) {
                        const bool opened = running != nil && error == nil;
                        // NSWorkspace completes on a concurrent queue. Capture
                        // no Browser/Profile/WebContents across this boundary.
                        dispatch_async(dispatch_get_main_queue(), ^{
                          ShowStatus(
                              weak_window,
                              opened ? Text(@"Seite übergeben", @"Page handed off")
                                     : Text(@"Browser konnte nicht geöffnet werden",
                                            @"Could not open browser"),
                              opened
                                  ? [NSString stringWithFormat:
                                        Text(@"An %@ übergeben. Die separate "
                                             @"Anmeldung und Wiedergabe erfolgen "
                                             @"dort.",
                                             @"Handed off to %@. Sign-in and "
                                             @"playback take place there."), name]
                                  : Text(@"Die Seite bleibt in Ahoi geöffnet. "
                                         @"Bitte erneut einen Browser wählen.",
                                         @"The page stays open in Ahoi. Please "
                                         @"choose a browser again."));
                        });
                      });
               }];
  return true;
}

}  // namespace

bool ShowBrowserChooser(gfx::NativeWindow parent,
                        const GURL& url,
                        bool off_the_record) {
  return ShowBrowserChooserImpl(
      parent, url, off_the_record,
      ^NSArray<NSURL*>*(NSURL* page) {
        return [NSWorkspace.sharedWorkspace URLsForApplicationsToOpenURL:page];
      },
      ^(NSArray<NSURL*>* pages, NSURL* application,
        NSWorkspaceOpenConfiguration* configuration, OpenCompletion completion) {
        [NSWorkspace.sharedWorkspace openURLs:pages
                        withApplicationAtURL:application
                               configuration:configuration
                           completionHandler:completion];
      });
}

bool ShowBrowserChooserForTesting(gfx::NativeWindow parent,
                                  const GURL& url,
                                  bool off_the_record,
                                  ApplicationQuery query,
                                  ApplicationOpen open) {
  CHECK(query);
  CHECK(open);
  return ShowBrowserChooserImpl(parent, url, off_the_record, query, open);
}

}  // namespace ahoi::media_handoff
