// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff_mac_testing.h"

#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/test/cocoa_helper.h"

namespace ahoi::media_handoff {
namespace {

bool ContainsText(NSView* view, NSString* de, NSString* en) {
  if ([view isKindOfClass:NSTextField.class]) {
    NSString* text = ((NSTextField*)view).stringValue;
    if ([text containsString:de] || [text containsString:en]) {
      return true;
    }
  }
  for (NSView* child in view.subviews) {
    if (ContainsText(child, de, en)) {
      return true;
    }
  }
  return false;
}

NSButton* FindButton(NSView* view, NSString* de, NSString* en) {
  if ([view isKindOfClass:NSButton.class]) {
    NSString* title = ((NSButton*)view).title;
    if ([title isEqualToString:de] || [title isEqualToString:en]) {
      return (NSButton*)view;
    }
  }
  for (NSView* child in view.subviews) {
    if (NSButton* button = FindButton(child, de, en)) {
      return button;
    }
  }
  return nil;
}

// True when some button in the sheet answers Return, as NSAlert's first
// button does by default; a held or repeated Return would then press it.
bool AnyButtonTakesReturn(NSView* view) {
  if ([view isKindOfClass:NSButton.class] &&
      [((NSButton*)view).keyEquivalent isEqualToString:@"\r"]) {
    return true;
  }
  for (NSView* child in view.subviews) {
    if (AnyButtonTakesReturn(child)) {
      return true;
    }
  }
  return false;
}

bool ClickDefaultButton(NSWindow* sheet) {
  NSView* button = sheet.defaultButtonCell.controlView;
  if (![button isKindOfClass:NSButton.class]) {
    return false;
  }
  [(NSButton*)button performClick:nil];
  return true;
}

class MediaHandoffMacTest : public ui::CocoaTest {
 protected:
  void SetUp() override {
    ui::CocoaTest::SetUp();
    parent_ = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 640, 480)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    parent_.releasedWhenClosed = NO;
    [parent_ orderFront:nil];
    ASSERT_TRUE(parent_.isVisible);

    // Read an existing macOS application as a valid bundle; never launch,
    // move, register or change it. All queries/opens below are per-test blocks.
    application_ = [NSWorkspace.sharedWorkspace
        URLForApplicationWithBundleIdentifier:@"com.apple.Safari"];
    application_ = application_.URLByResolvingSymlinksInPath
                       .URLByStandardizingPath;
    ASSERT_TRUE(application_);
    ASSERT_TRUE([NSFileManager.defaultManager
        isExecutableFileAtPath:[NSBundle bundleWithURL:application_]
                                   .executableURL.path]);
  }

  void TearDown() override {
    if (NSWindow* sheet = parent_.attachedSheet) {
      [parent_ endSheet:sheet returnCode:NSModalResponseCancel];
      EXPECT_TRUE(base::test::RunUntil(
          [&] { return parent_.attachedSheet == nil; }));
    }
    [parent_ close];
    parent_ = nil;
    base::RunLoop().RunUntilIdle();
    ui::CocoaTest::TearDown();
  }

  bool Show(ApplicationQuery query, ApplicationOpen open) {
    return ShowBrowserChooserForTesting(
        gfx::NativeWindow(parent_), GURL("https://example.test/watch?id=1#part"),
        false, query, open);
  }

  NSWindow* WaitForSheet(NSWindow* previous = nil) {
    const bool appeared = base::test::RunUntil([&] {
      return parent_.attachedSheet && parent_.attachedSheet != previous;
    });
    EXPECT_TRUE(appeared);
    return appeared ? parent_.attachedSheet : nil;
  }

  base::test::SingleThreadTaskEnvironment task_environment_{
      base::test::TaskEnvironment::MainThreadType::UI};
  NSWindow* __strong parent_ = nil;
  NSURL* __strong application_ = nil;
};

TEST_F(MediaHandoffMacTest, EmptyApplicationListShowsStatusWithoutOpening) {
  __block int queries = 0;
  __block int opens = 0;
  ASSERT_TRUE(Show(^NSArray<NSURL*>*(NSURL* page) {
    ++queries;
    return @[];
  }, ^(NSArray<NSURL*>* pages, NSURL* application,
       NSWorkspaceOpenConfiguration* configuration, OpenCompletion completion) {
    ++opens;
  }));
  NSWindow* status = WaitForSheet();
  ASSERT_TRUE(status);
  EXPECT_TRUE(ContainsText(status.contentView, @"Kein anderer Browser verfügbar",
                           @"No other browser available"));
  EXPECT_TRUE(parent_.isVisible);
  EXPECT_EQ(1, queries);
  EXPECT_EQ(0, opens);
}

TEST_F(MediaHandoffMacTest, RemovedSelectionShowsStatusWithoutFallback) {
  NSURL* application = application_;
  __block int queries = 0;
  __block int opens = 0;
  ASSERT_TRUE(Show(^NSArray<NSURL*>*(NSURL* page) {
    return ++queries == 1 ? @[ application ] : @[];
  }, ^(NSArray<NSURL*>* pages, NSURL* target,
       NSWorkspaceOpenConfiguration* configuration, OpenCompletion completion) {
    ++opens;
  }));
  NSWindow* chooser = WaitForSheet();
  ASSERT_TRUE(chooser);
  ASSERT_TRUE(ClickDefaultButton(chooser));
  NSWindow* status = WaitForSheet(chooser);
  ASSERT_TRUE(status);
  EXPECT_TRUE(ContainsText(status.contentView, @"Zielbrowser nicht mehr verfügbar",
                           @"Target browser is unavailable"));
  EXPECT_TRUE(parent_.isVisible);
  EXPECT_EQ(2, queries);
  EXPECT_EQ(0, opens);
}

TEST_F(MediaHandoffMacTest, BackgroundOpenFailureShowsStatus) {
  NSURL* application = application_;
  __block int opens = 0;
  __block OpenCompletion pending_completion = nil;
  ApplicationQuery query = ^NSArray<NSURL*>*(NSURL* page) {
    return @[ application ];
  };
  ApplicationOpen open =
      ^(NSArray<NSURL*>* pages, NSURL* target,
        NSWorkspaceOpenConfiguration* configuration, OpenCompletion completion) {
        ++opens;
        EXPECT_TRUE([target isEqual:application]);
        EXPECT_EQ(1u, pages.count);
        EXPECT_TRUE([pages.firstObject.absoluteString
            isEqualToString:@"https://example.test/watch?id=1#part"]);
        EXPECT_FALSE(configuration.allowsRunningApplicationSubstitution);
        pending_completion = [completion copy];
      };
  ASSERT_TRUE(Show(query, open));
  NSWindow* chooser = WaitForSheet();
  ASSERT_TRUE(chooser);
  ASSERT_TRUE(ClickDefaultButton(chooser));
  // Objective-C blocks can capture __block storage; C++ lambdas cannot.
  auto completion_ready = ^{ return pending_completion != nil; };
  ASSERT_TRUE(base::test::RunUntil([&] {
    return completion_ready() && parent_.attachedSheet == nil;
  }));
  OpenCompletion completion = pending_completion;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
    completion(nil, [NSError errorWithDomain:NSCocoaErrorDomain
                                       code:NSFileReadNoSuchFileError
                                   userInfo:nil]);
  });
  NSWindow* status = WaitForSheet();
  ASSERT_TRUE(status);
  EXPECT_TRUE(ContainsText(status.contentView,
                           @"Browser konnte nicht geöffnet werden",
                           @"Could not open browser"));
  EXPECT_TRUE(parent_.isVisible);
  EXPECT_EQ(1, opens);
}

TEST_F(MediaHandoffMacTest, HiddenOrClosedSourceCannotOpenPendingSelection) {
  NSURL* application = application_;
  __block int queries = 0;
  __block int opens = 0;
  ApplicationQuery query = ^NSArray<NSURL*>*(NSURL* page) {
    ++queries;
    return @[ application ];
  };
  ApplicationOpen open =
      ^(NSArray<NSURL*>* pages, NSURL* target,
        NSWorkspaceOpenConfiguration* configuration, OpenCompletion completion) {
        ++opens;
      };
  ASSERT_TRUE(Show(query, open));
  NSWindow* chooser = WaitForSheet();
  ASSERT_TRUE(chooser);
  // Hide before completing the real sheet so even a synchronous AppKit
  // completion sees a disappearing source. Closing alone could auto-cancel
  // the sheet and leave the pending-acceptance guard unexercised.
  [parent_ orderOut:nil];
  ASSERT_FALSE(parent_.isVisible);
  ASSERT_EQ(parent_, chooser.sheetParent);
  [parent_ endSheet:chooser returnCode:NSAlertFirstButtonReturn];
  [parent_ close];
  ASSERT_TRUE(base::test::RunUntil([&] { return chooser.sheetParent == nil; }));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(parent_.isVisible);
  EXPECT_FALSE(Show(query, open));
  EXPECT_EQ(1, queries);
  EXPECT_EQ(0, opens);
}

TEST_F(MediaHandoffMacTest, PrivateWarningNeedsADeliberateConfirmation) {
  __block int opens = 0;
  SafariOpen open = ^(const GURL& page) {
    ++opens;
  };
  const GURL page("https://www.netflix.com/de/?final=private");
  ASSERT_TRUE(
      ShowPrivateSafariWarningForTesting(gfx::NativeWindow(parent_), page, open));
  NSWindow* sheet = WaitForSheet();
  ASSERT_TRUE(sheet);
  EXPECT_TRUE(ContainsText(sheet.contentView, @"Private Sitzung verlassen?",
                           @"Leave the private session?"));
  // The notice's button title must not reappear on the confirmation: a late
  // or repeated press of "In Safari öffnen" cannot land on the sheet.
  EXPECT_FALSE(FindButton(sheet.contentView, @"In Safari öffnen",
                          @"Open in Safari"));
  NSButton* leave = FindButton(sheet.contentView, @"Safari trotzdem öffnen",
                               @"Open Safari Anyway");
  ASSERT_TRUE(leave);
  EXPECT_FALSE([sheet.defaultButtonCell.keyEquivalent isEqualToString:@"\r"]);
  EXPECT_FALSE(AnyButtonTakesReturn(sheet.contentView));
  EXPECT_EQ(0, opens);
  // A second request while the warning is up shows nothing more.
  EXPECT_FALSE(
      ShowPrivateSafariWarningForTesting(gfx::NativeWindow(parent_), page, open));

  NSButton* cancel = FindButton(sheet.contentView, @"Abbrechen", @"Cancel");
  ASSERT_TRUE(cancel);
  EXPECT_TRUE([cancel.keyEquivalent isEqualToString:@"\033"]);
  // Space on the focused button (full keyboard access) must not confirm.
  EXPECT_TRUE(sheet.initialFirstResponder == cancel);
  [cancel performClick:nil];
  ASSERT_TRUE(base::test::RunUntil([&] { return parent_.attachedSheet == nil; }));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(0, opens);
}

TEST_F(MediaHandoffMacTest, PrivateWarningOpensOnlyAfterTheConfirmation) {
  __block int opens = 0;
  __block GURL opened;
  const GURL page("https://www.netflix.com/de/?final=private3");
  ASSERT_TRUE(ShowPrivateSafariWarningForTesting(
      gfx::NativeWindow(parent_), page, ^(const GURL& url) {
        ++opens;
        opened = url;
      }));
  NSWindow* sheet = WaitForSheet();
  ASSERT_TRUE(sheet);
  NSButton* leave = FindButton(sheet.contentView, @"Safari trotzdem öffnen",
                               @"Open Safari Anyway");
  ASSERT_TRUE(leave);
  [leave performClick:nil];
  auto opened_once = ^{ return opens == 1; };
  // AppKit runs the completion while the sheet may still be animating out.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return opened_once() && parent_.attachedSheet == nil; }));
  EXPECT_EQ(page, opened);
  EXPECT_FALSE(parent_.attachedSheet);
}

TEST_F(MediaHandoffMacTest, PrivateWarningNeedsAVisibleParentAndWebAddress) {
  __block int opens = 0;
  SafariOpen open = ^(const GURL& page) {
    ++opens;
  };
  EXPECT_FALSE(ShowPrivateSafariWarningForTesting(
      gfx::NativeWindow(parent_), GURL("file:///etc/hosts"), open));
  [parent_ orderOut:nil];
  EXPECT_FALSE(ShowPrivateSafariWarningForTesting(
      gfx::NativeWindow(parent_), GURL("https://www.netflix.com/"), open));
  EXPECT_FALSE(parent_.attachedSheet);
  EXPECT_EQ(0, opens);
}

TEST_F(MediaHandoffMacTest, PrivateChooserIgnoresReturn) {
  NSURL* application = application_;
  __block int opens = 0;
  ASSERT_TRUE(ShowBrowserChooserForTesting(
      gfx::NativeWindow(parent_), GURL("https://example.test/watch"), true,
      ^NSArray<NSURL*>*(NSURL* page) {
        return @[ application ];
      },
      ^(NSArray<NSURL*>* pages, NSURL* target,
        NSWorkspaceOpenConfiguration* configuration,
        OpenCompletion completion) {
        ++opens;
      }));
  NSWindow* chooser = WaitForSheet();
  ASSERT_TRUE(chooser);
  EXPECT_FALSE([chooser.defaultButtonCell.keyEquivalent isEqualToString:@"\r"]);
  EXPECT_FALSE(AnyButtonTakesReturn(chooser.contentView));
  NSButton* cancel = FindButton(chooser.contentView, @"Abbrechen", @"Cancel");
  ASSERT_TRUE(cancel);
  EXPECT_TRUE(chooser.initialFirstResponder == cancel);
  EXPECT_EQ(0, opens);
}

}  // namespace
}  // namespace ahoi::media_handoff
