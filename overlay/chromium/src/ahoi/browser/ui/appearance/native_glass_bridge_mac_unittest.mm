// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import <AppKit/AppKit.h>

#include <memory>

#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/appearance/native_glass_bridge.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"

namespace ahoi::appearance {
namespace {

constexpr int kWidth = 400;
constexpr int kMargin = 16;
constexpr int kRadius = 12;

NativeBackdropSpec GlassSpec() {
  NativeBackdropSpec spec;
  spec.use_native_glass = true;
  spec.glass_tint = SkColorSetARGB(0x40, 0xFF, 0xFF, 0xFF);
  spec.opaque_fill = SK_ColorWHITE;
  return spec;
}

// The visible panel inside a bubble window of `window_height`, surrounded by
// the Views-drawn shadow margin.
gfx::Rect PanelRegion(int window_height) {
  return gfx::Rect(kMargin, kMargin, kWidth - 2 * kMargin,
                   window_height - 2 * kMargin);
}

class NativeGlassBridgeMacTest : public testing::Test {
 protected:
  void SetUp() override {
    if (!IsNativeMacGlassAvailable()) {
      GTEST_SKIP() << "NSGlassEffectView requires macOS 26";
    }
    // Never ordered in, so no window-server presentation is needed.
    window_ = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, kWidth, 200)
                  styleMask:NSWindowStyleMaskBorderless
                    backing:NSBackingStoreBuffered
                      defer:NO];
    window_.releasedWhenClosed = NO;
    bridge_ = std::make_unique<NativeChromeMaterialBridge>(
        gfx::NativeWindow(window_));
  }

  void TearDown() override {
    bridge_.reset();
    [window_ close];
    window_ = nil;
  }

  void ResizeWindow(int height) {
    [window_ setFrame:NSMakeRect(0, 0, kWidth, height) display:NO];
  }

  // The glass frame in Views coordinates (top-left origin of the window).
  gfx::Rect GlassRegionInWindow() const {
    NSView* content_view = window_.contentView;
    for (NSView* subview in content_view.subviews) {
      if ([subview isKindOfClass:NSClassFromString(@"NSGlassEffectView")]) {
        const NSRect frame = subview.frame;
        return gfx::Rect(NSMinX(frame),
                         NSHeight(content_view.bounds) - NSMaxY(frame),
                         NSWidth(frame), NSHeight(frame));
      }
    }
    return gfx::Rect();
  }

  NSWindow* __strong window_ = nil;
  std::unique_ptr<NativeChromeMaterialBridge> bridge_;
};

TEST_F(NativeGlassBridgeMacTest, GlassMatchesPanelRegion) {
  bridge_->ApplyToRegion(GlassSpec(), PanelRegion(200), kRadius);

  EXPECT_TRUE(bridge_->is_using_native_glass_for_testing());
  EXPECT_EQ(PanelRegion(200), GlassRegionInWindow());
}

// Chromium lays out Views for a new window size before AppKit resizes the
// content view (BridgedContentView -setFrameSize: updates the host first), so
// the panel region of the new size arrives while the content view still has
// the old height. The glass must still end up behind the panel.
TEST_F(NativeGlassBridgeMacTest, GlassFollowsPanelWhenWindowGrows) {
  bridge_->ApplyToRegion(GlassSpec(), PanelRegion(200), kRadius);

  bridge_->ApplyToRegion(GlassSpec(), PanelRegion(520), kRadius);
  ResizeWindow(520);

  EXPECT_EQ(PanelRegion(520), GlassRegionInWindow());
}

TEST_F(NativeGlassBridgeMacTest, GlassFollowsPanelWhenWindowShrinks) {
  ResizeWindow(520);
  bridge_->ApplyToRegion(GlassSpec(), PanelRegion(520), kRadius);

  bridge_->ApplyToRegion(GlassSpec(), PanelRegion(260), kRadius);
  ResizeWindow(260);

  EXPECT_EQ(PanelRegion(260), GlassRegionInWindow());
}

// Views keeps a top-left layout when only the window height changes; the
// glass stays anchored to the top of the panel like the Views panel does.
TEST_F(NativeGlassBridgeMacTest, GlassKeepsTopAnchorWithoutResync) {
  const gfx::Rect panel(kMargin, kMargin, kWidth - 2 * kMargin, 120);
  bridge_->ApplyToRegion(GlassSpec(), panel, kRadius);

  ResizeWindow(480);
  EXPECT_EQ(panel, GlassRegionInWindow());

  ResizeWindow(160);
  EXPECT_EQ(panel, GlassRegionInWindow());
}

}  // namespace
}  // namespace ahoi::appearance
