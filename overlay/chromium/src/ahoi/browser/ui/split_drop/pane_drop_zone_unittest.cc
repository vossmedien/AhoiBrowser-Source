// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/pane_drop_zone.h"

#include <optional>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::split_drop {
namespace {

constexpr gfx::Rect kPane(0, 0, 400, 300);

std::optional<DropZone> Expected(DropZone zone) {
  return zone;
}

TEST(PaneDropZoneTest, EdgeBandsSelectTheirOwnDirection) {
  EXPECT_EQ(Expected(DropZone::kLeft),
            ClassifyDropZone(gfx::Point(2, 150), kPane));
  EXPECT_EQ(Expected(DropZone::kRight),
            ClassifyDropZone(gfx::Point(398, 150), kPane));
  EXPECT_EQ(Expected(DropZone::kTop),
            ClassifyDropZone(gfx::Point(200, 2), kPane));
  EXPECT_EQ(Expected(DropZone::kBottom),
            ClassifyDropZone(gfx::Point(200, 298), kPane));
}

TEST(PaneDropZoneTest, NeutralCenterHasNoZone) {
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(200, 150), kPane).has_value());
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(150, 150), kPane).has_value());
}

TEST(PaneDropZoneTest, PointOutsideOrEmptyPaneHasNoZone) {
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(401, 150), kPane).has_value());
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(-1, 150), kPane).has_value());
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(10, 10), gfx::Rect()).has_value());
}

TEST(PaneDropZoneTest, ActivationFractionStaysBelowThePaneCenter) {
  const double fraction = DropZoneActivationFraction();
  EXPECT_GT(fraction, 0.0);
  EXPECT_LT(fraction, 0.5);
}

TEST(PaneDropZoneTest, ZoneSelectsAxisAndLeadingSide) {
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide,
            LayoutForZone(DropZone::kLeft));
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide,
            LayoutForZone(DropZone::kRight));
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            LayoutForZone(DropZone::kTop));
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            LayoutForZone(DropZone::kBottom));

  EXPECT_TRUE(IsLeadingZone(DropZone::kLeft));
  EXPECT_TRUE(IsLeadingZone(DropZone::kTop));
  EXPECT_FALSE(IsLeadingZone(DropZone::kRight));
  EXPECT_FALSE(IsLeadingZone(DropZone::kBottom));
}

TEST(PaneDropZoneTest, RetainedZoneSurvivesTheActivationBoundary) {
  // 0.40 of the width is outside the 0.34 activation band but inside the
  // retention surface, so a latched left zone keeps the drop stable.
  EXPECT_FALSE(ClassifyDropZone(gfx::Point(160, 150), kPane).has_value());
  EXPECT_EQ(Expected(DropZone::kLeft),
            ClassifyDropZone(gfx::Point(160, 150), kPane, DropZone::kLeft));
  EXPECT_EQ(Expected(DropZone::kRight),
            ClassifyDropZone(gfx::Point(240, 150), kPane, DropZone::kRight));

  // Retention never reaches the neutral center.
  EXPECT_FALSE(
      ClassifyDropZone(gfx::Point(200, 150), kPane, DropZone::kLeft)
          .has_value());
  // A different edge is still a valid target: retention holds the old zone
  // only while it stays plausible and never suppresses the newly nearest one.
  EXPECT_EQ(Expected(DropZone::kRight),
            ClassifyDropZone(gfx::Point(390, 150), kPane, DropZone::kLeft));
}

TEST(PaneDropPlanTest, TwoPaneReorderFollowsLeadingAndTrailingEdge) {
  const auto leading =
      PlanPaneDrop({1, 2}, 1, 2, DropZone::kLeft,
                   split_tabs::SplitTabLayout::kSideBySide,
                   /*source_is_member=*/true);
  ASSERT_TRUE(leading.has_value());
  EXPECT_EQ((std::vector<int>{1, 2}), leading->order);
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide, leading->layout);

  const auto trailing =
      PlanPaneDrop({1, 2}, 1, 2, DropZone::kBottom,
                   split_tabs::SplitTabLayout::kSideBySide,
                   /*source_is_member=*/true);
  ASSERT_TRUE(trailing.has_value());
  EXPECT_EQ((std::vector<int>{2, 1}), trailing->order);
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked, trailing->layout);
}

TEST(PaneDropPlanTest, ThreePaneCrossAxisKeepsLayoutAndNamesTheMainPane) {
  // Pointing at the bottom edge of the last pane keeps the split's columns and
  // makes the untouched middle pane the leading main pane.
  const auto plan = PlanPaneDrop({10, 11, 12}, 10, 12, DropZone::kBottom,
                                 split_tabs::SplitTabLayout::kSideBySide,
                                 /*source_is_member=*/true);
  ASSERT_TRUE(plan.has_value());
  EXPECT_EQ((std::vector<int>{11, 12, 10}), plan->order);
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide, plan->layout);
  EXPECT_EQ(split_tabs::SplitTabArrangement::kMainStart, plan->arrangement);
}

TEST(PaneDropPlanTest, FourPaneGridMovesTheSourceIntoTheTargetSlot) {
  const auto plan = PlanPaneDrop({10, 11, 12, 13}, 13, 11, DropZone::kRight,
                                 split_tabs::SplitTabLayout::kSideBySide,
                                 /*source_is_member=*/true);
  ASSERT_TRUE(plan.has_value());
  EXPECT_EQ((std::vector<int>{10, 13, 11, 12}), plan->order);
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide, plan->layout);
}

TEST(PaneDropPlanTest, AddingAThirdPaneUsesThePointedEdgeAndArrangement) {
  const auto plan = PlanPaneDrop({10, 11}, 20, 11, DropZone::kTop,
                                 split_tabs::SplitTabLayout::kSideBySide,
                                 /*source_is_member=*/false);
  ASSERT_TRUE(plan.has_value());
  EXPECT_EQ((std::vector<int>{10, 20, 11}), plan->order);
  EXPECT_EQ(split_tabs::SplitTabLayout::kSideBySide, plan->layout);
  EXPECT_EQ(split_tabs::SplitTabArrangement::kMainStart, plan->arrangement);
}

TEST(PaneDropPlanTest, FifthPaneAndUnknownHandlesHaveNoPlan) {
  EXPECT_FALSE(PlanPaneDrop({10, 11, 12, 13}, 20, 11, DropZone::kLeft,
                            split_tabs::SplitTabLayout::kSideBySide,
                            /*source_is_member=*/false)
                   .has_value());
  // A member that is not part of the target order cannot be planned.
  EXPECT_FALSE(PlanPaneDrop({10, 11}, 12, 11, DropZone::kLeft,
                            split_tabs::SplitTabLayout::kSideBySide,
                            /*source_is_member=*/true)
                   .has_value());
  EXPECT_FALSE(PlanPaneDrop({10, 11}, 10, 13, DropZone::kLeft,
                            split_tabs::SplitTabLayout::kSideBySide,
                            /*source_is_member=*/false)
                   .has_value());
  EXPECT_FALSE(PlanPaneDrop({10, 11}, 10, 10, DropZone::kLeft,
                            split_tabs::SplitTabLayout::kSideBySide,
                            /*source_is_member=*/true)
                   .has_value());
}

}  // namespace
}  // namespace ahoi::split_drop
