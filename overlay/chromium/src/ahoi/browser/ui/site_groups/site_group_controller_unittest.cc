// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Desktop controller contract of T3: threshold formation, the SG-T3 hysteresis,
// SG-O3 exemptions, the A2/A4/SG-X2 exclusions and deterministic ordering.

#include "ahoi/browser/ui/site_groups/site_group_controller.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "ahoi/browser/ui/site_groups/site_group_planner.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::site_groups {
namespace {

constexpr char kSpaceA[] = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
constexpr char kSpaceB[] = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb";

SiteGroupTab Tab(const char* url, std::string space_id = kSpaceA) {
  return SiteGroupTab{.url = GURL(url), .space_id = std::move(space_id)};
}

// Saved/tree-parented tab, tab in a folder or user group, or a tab of a
// private window (A2, A4, SG-X2): excluded from the plan entirely.
SiteGroupTab Excluded(const char* url, std::string space_id = kSpaceA) {
  SiteGroupTab tab = Tab(url, std::move(space_id));
  tab.eligible = false;
  return tab;
}

// SG-O3: the user dragged this tab out of its group.
SiteGroupTab Exempt(const char* url, std::string space_id = kSpaceA) {
  SiteGroupTab tab = Tab(url, std::move(space_id));
  tab.exempt = true;
  return tab;
}

SiteGroupRule Rule(std::string id, std::vector<std::string> domains) {
  SiteGroupRule rule;
  rule.id = std::move(id);
  rule.name = rule.id;
  rule.domains = std::move(domains);
  rule.color = "blue";
  rule.origin = RuleOrigin::kUser;
  return rule;
}

SiteGroupSettings ThresholdOnly(int threshold) {
  SiteGroupSettings settings;
  settings.threshold = threshold;
  return settings;
}

PlannedGroup Group(std::string key, std::vector<std::size_t> tabs) {
  PlannedGroup group;
  group.key = std::move(key);
  group.tabs = std::move(tabs);
  return group;
}

}  // namespace

TEST(SiteGroupControllerTest, ThresholdFormsGroupFromStripOrder) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(3));
  const std::vector<SiteGroupTab> tabs = {
      Tab("https://www.example.com/1"), Tab("https://news.example.com/2"),
      Tab("https://example.org/a"), Tab("https://example.com/3"),
      Tab("https://example.org/b")};
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  ASSERT_EQ(1u, plans.size());
  EXPECT_EQ(kSpaceA, plans[0].space_id);
  EXPECT_EQ((std::vector<PlannedGroup>{Group("auto:example.com", {0, 1, 3})}),
            plans[0].groups);
  // example.org has two tabs, below the threshold of three.
  EXPECT_EQ((std::vector<std::size_t>{2, 4}), plans[0].ungrouped);
  EXPECT_EQ((std::vector<AutoGroupId>{{kSpaceA, "", "example.com"}}),
            controller.existing_auto());
}

TEST(SiteGroupControllerTest, ExistingGroupSurvivesUntilOneTabRemains) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(3));
  std::vector<SiteGroupTab> tabs = {Tab("https://example.com/1"),
                                    Tab("https://example.com/2"),
                                    Tab("https://example.com/3")};
  ASSERT_EQ((std::vector<PlannedGroup>{Group("auto:example.com", {0, 1, 2})}),
            controller.Update(tabs)[0].groups);

  // SG-T3: two remaining tabs keep the existing group instead of flapping.
  tabs.pop_back();
  const std::vector<SpacePlan> kept = controller.Update(tabs);
  EXPECT_EQ((std::vector<PlannedGroup>{Group("auto:example.com", {0, 1})}),
            kept[0].groups);
  EXPECT_TRUE(kept[0].ungrouped.empty());

  // One remaining tab dissolves it and drops the hysteresis entry.
  tabs.pop_back();
  const std::vector<SpacePlan> dissolved = controller.Update(tabs);
  EXPECT_TRUE(dissolved[0].groups.empty());
  EXPECT_EQ((std::vector<std::size_t>{0}), dissolved[0].ungrouped);
  EXPECT_TRUE(controller.existing_auto().empty());
}

TEST(SiteGroupControllerTest, ExemptTabStaysOutAndCountsForNoThreshold) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(3));
  // Three tabs of one site, one of them exempt: no group forms at all.
  const std::vector<SiteGroupTab> below = {
      Tab("https://example.com/1"), Exempt("https://example.com/2"),
      Tab("https://example.com/3")};
  const std::vector<SpacePlan> plans = controller.Update(below);
  ASSERT_EQ(1u, plans.size());
  EXPECT_TRUE(plans[0].groups.empty());
  EXPECT_EQ((std::vector<std::size_t>{0, 1, 2}), plans[0].ungrouped);
  EXPECT_TRUE(controller.existing_auto().empty());
}

TEST(SiteGroupControllerTest, ExemptTabStaysOutOfAnExistingGroup) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(3));
  std::vector<SiteGroupTab> tabs = {Tab("https://example.com/1"),
                                    Tab("https://example.com/2"),
                                    Tab("https://example.com/3")};
  ASSERT_EQ(1u, controller.Update(tabs)[0].groups.size());

  // The user drags the middle tab out. Two tabs remain, so the hysteresis
  // keeps the group, but the exempt tab is not reclaimed (SG-O3).
  tabs[1] = Exempt("https://example.com/2");
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  EXPECT_EQ((std::vector<PlannedGroup>{Group("auto:example.com", {0, 2})}),
            plans[0].groups);
  EXPECT_EQ((std::vector<std::size_t>{1}), plans[0].ungrouped);
}

TEST(SiteGroupControllerTest, ExcludedTabsStayOutOfThePlan) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(2));
  const std::vector<SiteGroupTab> tabs = {
      Excluded("https://example.com/1"), Tab("https://example.com/2"),
      Excluded("https://example.com/3"), Tab("https://example.com/4")};
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  ASSERT_EQ(1u, plans.size());
  // Indices stay strip indices even though two tabs are excluded.
  EXPECT_EQ((std::vector<PlannedGroup>{Group("auto:example.com", {1, 3})}),
            plans[0].groups);

  // A private window (A4) is excluded as a whole: it yields no space plan.
  const std::vector<SiteGroupTab> private_window = {
      Excluded("https://example.com/5", kSpaceB),
      Excluded("https://example.com/6", kSpaceB)};
  EXPECT_TRUE(controller.Update(private_window).empty());
  EXPECT_TRUE(controller.existing_auto().empty());
}

TEST(SiteGroupControllerTest, PartitionsFormSeparateGroups) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(2));
  std::vector<SiteGroupTab> tabs = {Tab("https://example.com/1"),
                                    Tab("https://example.com/2")};
  tabs[1].partition = "site-session";
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  // Group identity is (space, partition, domain) (A6): one tab each.
  EXPECT_TRUE(plans[0].groups.empty());
  EXPECT_EQ((std::vector<std::size_t>{0, 1}), plans[0].ungrouped);
  EXPECT_TRUE(controller.existing_auto().empty());
}

TEST(SiteGroupControllerTest, GroupsFollowRuleOrderThenFirstTab) {
  SiteGroupController controller;
  SiteGroupSettings settings = ThresholdOnly(2);
  settings.rules = {Rule("user-alpha", {"alpha.test"}),
                    Rule("user-beta", {"beta.test"})};
  controller.SetSettings(settings);
  const std::vector<SiteGroupTab> tabs = {
      Tab("https://example.com/0"), Tab("https://beta.test/1"),
      Tab("https://alpha.test/2"), Tab("https://shop.example.com/3"),
      Tab("https://alpha.test/4"), Tab("https://example.com/5", kSpaceB)};
  const std::vector<PlannedGroup> expected = {
      Group("user-alpha", {2, 4}), Group("user-beta", {1}),
      Group("auto:example.com", {0, 3})};
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  ASSERT_EQ(2u, plans.size());
  EXPECT_EQ(kSpaceA, plans[0].space_id);
  EXPECT_EQ(expected, plans[0].groups);
  // Spaces follow their first eligible tab: B starts at index 5.
  EXPECT_EQ(kSpaceB, plans[1].space_id);
  EXPECT_EQ((std::vector<std::size_t>{5}), plans[1].ungrouped);
  // Repeated passes over the same strip stay stable (no hysteresis drift).
  EXPECT_EQ(plans, controller.Update(tabs));
}

TEST(SiteGroupControllerTest, ClearExistingAutoForgetsTheHysteresis) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(3));
  controller.Update({Tab("https://example.com/1"), Tab("https://example.com/2"),
                     Tab("https://example.com/3")});
  ASSERT_EQ(1u, controller.existing_auto().size());

  // A discarded plan (drag in progress, session restore) must not keep a group
  // alive: after clearing, two tabs need the full threshold again.
  controller.ClearExistingAuto();
  EXPECT_TRUE(controller.existing_auto().empty());
  const std::vector<SpacePlan> plans = controller.Update(
      {Tab("https://example.com/1"), Tab("https://example.com/2")});
  EXPECT_TRUE(plans[0].groups.empty());
  EXPECT_EQ((std::vector<std::size_t>{0, 1}), plans[0].ungrouped);
}

TEST(SiteGroupControllerTest, ThresholdOffDissolvesExistingGroups) {
  SiteGroupController controller;
  controller.SetSettings(ThresholdOnly(2));
  const std::vector<SiteGroupTab> tabs = {Tab("https://example.com/1"),
                                          Tab("https://example.com/2")};
  ASSERT_EQ(1u, controller.Update(tabs)[0].groups.size());
  EXPECT_EQ(1u, controller.existing_auto().size());

  // SG-O4: threshold 0 dissolves the groups of the last pass.
  controller.SetSettings(ThresholdOnly(kThresholdOff));
  EXPECT_TRUE(controller.existing_auto().empty());
  const std::vector<SpacePlan> plans = controller.Update(tabs);
  EXPECT_TRUE(plans[0].groups.empty());
  EXPECT_EQ((std::vector<std::size_t>{0, 1}), plans[0].ungrouped);
}

}  // namespace ahoi::site_groups
