// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <vector>

#include "base/functional/bind.h"
#include "chrome/browser/ui/thumbnails/thumbnail_readiness_tracker.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/test/mock_navigation_handle.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

using Readiness = ThumbnailReadinessTracker::Readiness;
class SidebarThumbnailReadinessTest : public ChromeRenderViewHostTestHarness {
};

TEST_F(SidebarThumbnailReadinessTest,
       OnLoadBeforeNavigationFinishPreservesFinalCaptureReadiness) {
  std::vector<Readiness> states;
  ThumbnailReadinessTracker tracker(
      web_contents(), base::BindRepeating(
                          [](std::vector<Readiness>* states, Readiness readiness) {
                            states->push_back(readiness);
                          },
                          &states));
  content::MockNavigationHandle first(GURL("https://example.invalid/first"),
                                      main_rfh());
  tracker.DidStartNavigation(&first);
  tracker.DocumentOnLoadCompletedInPrimaryMainFrame();
  tracker.DidFinishNavigation(&first);
  EXPECT_EQ((std::vector<Readiness>{Readiness::kReadyForFinalCapture}), states);

  content::MockNavigationHandle next(GURL("https://example.invalid/next"),
                                     main_rfh());
  tracker.DidStartNavigation(&next);
  tracker.DidFinishNavigation(&next);
  tracker.DocumentOnLoadCompletedInPrimaryMainFrame();
  EXPECT_EQ((std::vector<Readiness>{Readiness::kReadyForFinalCapture,
                                  Readiness::kNotReady,
                                  Readiness::kReadyForInitialCapture,
                                  Readiness::kReadyForFinalCapture}),
            states);
}

}  // namespace
}  // namespace ahoi::sidebar
