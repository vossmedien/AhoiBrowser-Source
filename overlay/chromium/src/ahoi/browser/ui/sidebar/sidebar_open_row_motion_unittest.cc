// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_open_row_motion.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "base/functional/callback_helpers.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

class SidebarOpenRowMotionTest : public test_support::SessionBridgeTest {
 protected:
  void Add(const char* url) { AddTab(browser(), GURL(url)); }

  // Replaces every row the way the sidebar does. New tabs come first.
  void Rebuild(bool filtered = false) {
    rows_.RemoveAllChildViews();
    TabStripModel* const model = browser()->GetTabStripModel();
    for (int index = 0; index < model->count(); ++index) {
      rows_.AddChildView(CreateOpenTabRowView(
          model->GetTabAtIndex(index), std::nullopt, ui::ImageModel(),
          std::nullopt, std::u16string(), false, false, false,
          base::DoNothing(), base::DoNothing(), {}, base::DoNothing(),
          base::DoNothing(), base::DoNothing(), base::DoNothing(), {}, {},
          nullptr));
    }
    motion_.OnRowsRebuilt(space_, filtered);
  }

  int Height(size_t row) const {
    return rows_.children()[row]->GetPreferredSize().height();
  }
  int Gap(size_t row) const {
    const gfx::Insets* const margins =
        rows_.children()[row]->GetProperty(views::kMarginsKey);
    return margins ? margins->top() : 0;
  }

  gfx::AnimationTestApi::RenderModeResetter rich_ =
      gfx::AnimationTestApi::SetRichAnimationRenderMode(
          gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  const base::Uuid space_ = base::Uuid::GenerateRandomV4();
  views::View rows_;
  SidebarOpenRowMotion motion_{rows_};
};

TEST_F(SidebarOpenRowMotionTest, NewRowGrowsAndSurvivesARebuild) {
  Add("https://a.example/");
  Rebuild();
  // The first list appears at once.
  EXPECT_FALSE(motion_.is_animating());
  const int full = Height(0);

  Add("https://b.example/");
  Rebuild();
  ASSERT_TRUE(motion_.is_animating());
  EXPECT_EQ(0, Height(0));
  EXPECT_EQ(full, Height(1));

  motion_.animation_for_testing()->SetCurrentValue(0.3);
  Rebuild();
  EXPECT_TRUE(motion_.is_animating());
  const int underway = Height(0);
  EXPECT_GT(underway, 0);
  EXPECT_LT(underway, full);

  motion_.animation_for_testing()->End();
  EXPECT_FALSE(motion_.is_animating());
  EXPECT_EQ(full, Height(0));
}

TEST_F(SidebarOpenRowMotionTest, ClosedRowLeavesAGapThatCloses) {
  Add("https://a.example/");
  Add("https://b.example/");
  Rebuild();
  const int full = Height(0);
  browser()->GetTabStripModel()->CloseWebContentsAt(0,
                                                    TabCloseTypes::CLOSE_NONE);
  Rebuild();
  ASSERT_TRUE(motion_.is_animating());
  EXPECT_EQ(full, Gap(0));
  motion_.animation_for_testing()->End();
  EXPECT_EQ(0, Gap(0));
}

TEST_F(SidebarOpenRowMotionTest, FoldingAGroupIsNoClosedTab) {
  Add("https://a.example/");
  Add("https://b.example/");
  Rebuild();
  rows_.children()[0]->SetVisible(false);
  motion_.OnRowsRebuilt(space_, /*filtered=*/false);
  EXPECT_FALSE(motion_.is_animating());
  EXPECT_EQ(0, Gap(1));
}

TEST_F(SidebarOpenRowMotionTest, FilterAndBulkChangeAppearAtOnce) {
  Add("https://a.example/");
  Rebuild();
  Add("https://b.example/");
  Rebuild(/*filtered=*/true);
  EXPECT_FALSE(motion_.is_animating());
  // Leaving the filter is no new tab either.
  Rebuild();
  EXPECT_FALSE(motion_.is_animating());
  for (int count = 0; count < 5; ++count) {
    Add("https://c.example/");
  }
  Rebuild();
  EXPECT_FALSE(motion_.is_animating());
}

}  // namespace
}  // namespace ahoi::sidebar
