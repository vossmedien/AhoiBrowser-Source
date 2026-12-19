// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"

#include <memory>
#include <optional>

#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/test/run_until.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/navigation_simulator.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/unowned_user_data/unowned_user_data_host.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

using ::testing::Return;
using ::testing::ReturnRef;

// One split pane: a test renderer with Chromium's real ThumbnailTabHelper and
// a sidebar cache observing it. The test controls the viewport and split.
struct Pane {
  std::unique_ptr<content::WebContents> contents;
  ui::UnownedUserDataHost user_data_host;
  tabs::MockTabInterface tab;
  base::WeakPtrFactory<tabs::TabInterface> weak_factory{&tab};
  std::optional<split_tabs::SplitTabId> split;
  std::unique_ptr<ThumbnailTabHelper> helper;
  std::unique_ptr<CachedTabThumbnail> cache;

  void SetViewport(const gfx::Size& size) {
    contents->GetRenderWidgetHostView()->SetSize(size);
  }
};

class SidebarTabThumbnailCacheTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    left_ = CreatePane(GURL("https://left.example.invalid/"));
    right_ = CreatePane(GURL("https://right.example.invalid/"));
  }

  void TearDown() override {
    // Each subscription reports to its helper's tracker when it ends.
    for (Pane* pane : {left_.get(), right_.get()}) {
      pane->cache.reset();
      pane->helper.reset();
    }
    left_.reset();
    right_.reset();
    ChromeRenderViewHostTestHarness::TearDown();
  }

  std::unique_ptr<Pane> CreatePane(const GURL& url) {
    auto pane = std::make_unique<Pane>();
    pane->contents = CreateTestWebContents();
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        pane->contents.get(), url);
    pane->contents->WasShown();
    pane->SetViewport(gfx::Size(1200, 800));
    Pane* const raw = pane.get();
    ON_CALL(raw->tab, GetContents()).WillByDefault(Return(raw->contents.get()));
    ON_CALL(raw->tab, GetUnownedUserDataHost())
        .WillByDefault(ReturnRef(raw->user_data_host));
    ON_CALL(raw->tab, GetWeakPtr()).WillByDefault([raw]() {
      return raw->weak_factory.GetWeakPtr();
    });
    ON_CALL(raw->tab, GetSplit()).WillByDefault([raw]() { return raw->split; });
    raw->helper =
        std::make_unique<ThumbnailTabHelper>(raw->tab, raw->contents.get());
    raw->cache = std::make_unique<CachedTabThumbnail>(base::DoNothing());
    raw->cache->Observe(&raw->tab);
    return pane;
  }

  // Publishes a new capture the way ThumbnailTabHelper stores one.
  static void PublishCapture(Pane& pane, const gfx::Size& size) {
    SkBitmap bitmap;
    bitmap.allocN32Pixels(size.width(), size.height());
    bitmap.eraseColor(SK_ColorBLUE);
    pane.helper->thumbnail()->AssignSkBitmap(bitmap);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return pane.cache->image().size() == size; }));
  }

  // Asks Chromium to publish the data it already holds again, as
  // CachedTabThumbnail::Refresh() does after a tab change.
  void RepublishExistingCapture(Pane& pane) {
    pane.helper->thumbnail()->RequestThumbnailImage();
    task_environment()->RunUntilIdle();
  }

  void CreateSplit(const gfx::Size& pane_size) {
    const split_tabs::SplitTabId split = split_tabs::SplitTabId::GenerateNew();
    for (Pane* pane : {left_.get(), right_.get()}) {
      pane->split = split;
      pane->contents->WasShown();
      pane->SetViewport(pane_size);
    }
  }

  std::unique_ptr<Pane> left_;
  std::unique_ptr<Pane> right_;
};

TEST_F(SidebarTabThumbnailCacheTest, SplitCreationInvalidatesEveryPaneCapture) {
  // The left tab is active; the right one was captured while backgrounded.
  PublishCapture(*left_, gfx::Size(1200, 800));
  PublishCapture(*right_, gfx::Size(1200, 800));
  right_->contents->WasHidden();
  EXPECT_FALSE(left_->cache->NeedsFreshCapture(&left_->tab));

  // Creating the split narrows both visible panes but captures nothing.
  CreateSplit(gfx::Size(600, 800));
  for (Pane* pane : {left_.get(), right_.get()}) {
    EXPECT_TRUE(pane->cache->NeedsFreshCapture(&pane->tab));
    EXPECT_TRUE(pane->cache->image().isNull());
    // Refresh() after the split republishes the wide capture; it stays
    // dropped until a new capture arrives.
    RepublishExistingCapture(*pane);
    EXPECT_TRUE(pane->cache->image().isNull());
    EXPECT_TRUE(pane->cache->NeedsFreshCapture(&pane->tab));
  }

  PublishCapture(*left_, gfx::Size(600, 800));
  PublishCapture(*right_, gfx::Size(600, 800));
  EXPECT_EQ(gfx::Size(600, 800), left_->cache->image().size());
  EXPECT_EQ(gfx::Size(600, 800), right_->cache->image().size());
}

TEST_F(SidebarTabThumbnailCacheTest, ResizeInvalidatesEveryPaneCapture) {
  CreateSplit(gfx::Size(490, 724));
  PublishCapture(*left_, gfx::Size(490, 724));
  PublishCapture(*right_, gfx::Size(490, 724));

  for (Pane* pane : {left_.get(), right_.get()}) {
    pane->SetViewport(gfx::Size(620, 800));
    EXPECT_TRUE(pane->cache->NeedsFreshCapture(&pane->tab));
    EXPECT_TRUE(pane->cache->image().isNull());
    RepublishExistingCapture(*pane);
    EXPECT_TRUE(pane->cache->image().isNull());
    PublishCapture(*pane, gfx::Size(620, 800));
    EXPECT_EQ(gfx::Size(620, 800), pane->cache->image().size());
  }
}

TEST_F(SidebarTabThumbnailCacheTest, SplitMembershipAloneInvalidatesCapture) {
  PublishCapture(*left_, gfx::Size(1200, 800));

  left_->split = split_tabs::SplitTabId::GenerateNew();
  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
  EXPECT_TRUE(left_->cache->image().isNull());
}

TEST_F(SidebarTabThumbnailCacheTest, RepublicationAfterSplitDoesNotAdoptIt) {
  PublishCapture(*left_, gfx::Size(1200, 800));

  // A tab change can republish before the first hover after the split.
  CreateSplit(gfx::Size(600, 800));
  left_->cache->Refresh(&left_->tab);
  task_environment()->RunUntilIdle();
  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
}

TEST_F(SidebarTabThumbnailCacheTest, LateOlderDecodeKeepsTheFreshCapture) {
  PublishCapture(*left_, gfx::Size(1200, 800));
  CreateSplit(gfx::Size(600, 800));

  // The wide capture's republication is still decoding when the fresh
  // hover invalidates it; Chromium must discard that decode.
  left_->helper->thumbnail()->RequestThumbnailImage();
  ASSERT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
  PublishCapture(*left_, gfx::Size(600, 800));
  task_environment()->RunUntilIdle();
  EXPECT_EQ(gfx::Size(600, 800), left_->cache->image().size());
}

TEST_F(SidebarTabThumbnailCacheTest,
       FirstHoverRejectsCapturePublishedAfterSplitCreation) {
  // CopyFromSurface/compression can start before the split and publish after
  // its layout. Publication-time geometry must not certify that wide image.
  SkBitmap bitmap;
  bitmap.allocN32Pixels(1200, 800);
  bitmap.eraseColor(SK_ColorBLUE);
  left_->helper->thumbnail()->AssignSkBitmap(bitmap);
  CreateSplit(gfx::Size(600, 800));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return left_->cache->image().size() == gfx::Size(1200, 800); }));

  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
  EXPECT_TRUE(left_->cache->image().isNull());
  EXPECT_FALSE(left_->helper->thumbnail()->has_data());
  RepublishExistingCapture(*left_);
  EXPECT_TRUE(left_->cache->image().isNull());
  PublishCapture(*left_, gfx::Size(600, 800));
}

TEST_F(SidebarTabThumbnailCacheTest, CaptureFromBeforeObservationIsRecaptured) {
  PublishCapture(*left_, gfx::Size(1200, 800));
  CreateSplit(gfx::Size(600, 800));

  // A rebuilt sidebar observes the pre-split capture without its geometry.
  CachedTabThumbnail rebuilt(base::DoNothing());
  rebuilt.Observe(&left_->tab);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !rebuilt.image().isNull(); }));
  EXPECT_TRUE(rebuilt.NeedsFreshCapture(&left_->tab));
  EXPECT_TRUE(rebuilt.image().isNull());
}

TEST_F(SidebarTabThumbnailCacheTest, HiddenTabKeepsItsLastVisibleCapture) {
  PublishCapture(*left_, gfx::Size(1200, 800));

  // A hidden surface cannot be copied again; dropping would leave no image.
  left_->contents->WasHidden();
  left_->SetViewport(gfx::Size(900, 700));
  EXPECT_FALSE(left_->cache->NeedsFreshCapture(&left_->tab));
  EXPECT_EQ(gfx::Size(1200, 800), left_->cache->image().size());
}

TEST_F(SidebarTabThumbnailCacheTest, SurfaceWithoutSizeKeepsTheCapture) {
  PublishCapture(*left_, gfx::Size(1200, 800));

  // A crashed or detached renderer reports no size and cannot be captured.
  left_->SetViewport(gfx::Size());
  EXPECT_FALSE(left_->cache->NeedsFreshCapture(&left_->tab));
  EXPECT_EQ(gfx::Size(1200, 800), left_->cache->image().size());
}

TEST_F(SidebarTabThumbnailCacheTest, PrivacyClearStillEmptiesTheCache) {
  PublishCapture(*left_, gfx::Size(1200, 800));

  left_->helper->thumbnail()->ClearData();
  EXPECT_TRUE(left_->cache->image().isNull());
  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
}

TEST_F(SidebarTabThumbnailCacheTest,
       PauseSubscriptionReleasesObservationAndResumesLazily) {
  PublishCapture(*left_, gfx::Size(1200, 800));
  ASSERT_TRUE(left_->cache->is_subscribed());

  // Pausing drops Chromium's ThumbnailImage::Subscription while keeping the
  // decoded preview image ready for drag/re-hover.
  left_->cache->PauseSubscription();
  EXPECT_FALSE(left_->cache->is_subscribed());
  EXPECT_EQ(gfx::Size(1200, 800), left_->cache->image().size());

  // Resuming with unchanged underlying data re-subscribes without clearing.
  left_->cache->Observe(&left_->tab);
  EXPECT_TRUE(left_->cache->is_subscribed());
  EXPECT_EQ(gfx::Size(1200, 800), left_->cache->image().size());

  // While paused, a background capture does not eagerly push/decode into the
  // cache and image() never leaks the superseded 1200x800 preview before
  // hover/drag resumes observation and decodes the replacement.
  left_->cache->PauseSubscription();
  SkBitmap updated;
  updated.allocN32Pixels(640, 480);
  updated.eraseColor(SK_ColorGREEN);
  left_->helper->thumbnail()->AssignSkBitmap(updated);
  task_environment()->RunUntilIdle();
  EXPECT_TRUE(left_->cache->IsStaleWhilePaused());
  EXPECT_TRUE(left_->cache->image().isNull());

  left_->cache->Observe(&left_->tab);
  EXPECT_TRUE(left_->cache->is_subscribed());
  EXPECT_FALSE(left_->cache->IsStaleWhilePaused());
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return left_->cache->image().size() == gfx::Size(640, 480); }));
}

TEST_F(SidebarTabThumbnailCacheTest,
       PrivacyClearWhilePausedDropsStaleImageOnResumeOrHoverCheck) {
  PublishCapture(*left_, gfx::Size(1200, 800));
  left_->cache->PauseSubscription();
  ASSERT_FALSE(left_->cache->is_subscribed());

  left_->helper->thumbnail()->ClearData();
  // Even before NeedsFreshCapture()/Observe() runs (e.g. a drag gesture that
  // reads image() first), a privacy-cleared paused thumbnail must never leak.
  EXPECT_TRUE(left_->cache->IsStaleWhilePaused());
  EXPECT_TRUE(left_->cache->image().isNull());
  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
  EXPECT_TRUE(left_->cache->image().isNull());

  // Repeat with Observe() first after a paused privacy clear.
  left_->cache->Observe(&left_->tab);
  PublishCapture(*left_, gfx::Size(1200, 800));
  left_->cache->PauseSubscription();
  left_->helper->thumbnail()->ClearData();
  EXPECT_TRUE(left_->cache->IsStaleWhilePaused());
  EXPECT_TRUE(left_->cache->image().isNull());
  left_->cache->Observe(&left_->tab);
  EXPECT_TRUE(left_->cache->is_subscribed());
  EXPECT_FALSE(left_->cache->IsStaleWhilePaused());
  EXPECT_TRUE(left_->cache->image().isNull());
  EXPECT_TRUE(left_->cache->NeedsFreshCapture(&left_->tab));
}

}  // namespace
}  // namespace ahoi::sidebar
