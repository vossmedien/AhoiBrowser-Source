// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_rows.h"

#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_controller.h"
#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::site_groups {
namespace {

constexpr char kSpace[] = "11111111-1111-4111-8111-111111111111";

std::vector<SiteGroupRow> Rows(std::vector<std::vector<std::string>> pages) {
  std::vector<SiteGroupRow> rows;
  for (const std::vector<std::string>& row_pages : pages) {
    SiteGroupRow row;
    for (const std::string& page : row_pages) {
      row.pages.emplace_back(page);
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

using Indices = std::vector<std::size_t>;

TEST(SiteGroupRowsTest, CollectsSitesAboveTheOtherTabs) {
  SiteGroupController controller;
  const RowPlan plan = PlanRows(controller, DefaultSettings(), kSpace,
                                Rows({{"https://mail.example/"},
                                      {"https://claude.ai/"},
                                      {"https://www.youtube.com/watch?v=1"},
                                      {"chrome://settings/"},
                                      {"https://m.youtube.com/"},
                                      {"https://chatgpt.com/"}}));
  ASSERT_EQ(2u, plan.groups.size());
  EXPECT_EQ("YouTube", plan.groups[0].name);
  EXPECT_EQ("red", plan.groups[0].color);
  EXPECT_EQ((Indices{2, 4}), plan.groups[0].rows);
  EXPECT_EQ("KI", plan.groups[1].name);
  EXPECT_EQ((Indices{1, 5}), plan.groups[1].rows);
  EXPECT_EQ((Indices{0, 3}), plan.rest);
}

TEST(SiteGroupRowsTest, NeverSplitsASplit) {
  SiteGroupController controller;
  const RowPlan plan =
      PlanRows(controller, DefaultSettings(), kSpace,
               Rows({{"https://claude.ai/", "https://mail.example/"},
                     {"https://claude.ai/", "https://chatgpt.com/"}}));
  ASSERT_EQ(1u, plan.groups.size());
  EXPECT_EQ(Indices{1}, plan.groups[0].rows);
  EXPECT_EQ(2u, plan.groups[0].tab_count);
  EXPECT_EQ(Indices{0}, plan.rest);
}

TEST(SiteGroupRowsTest, LeavesFoldersAndDraggedTabsAlone) {
  SiteGroupController controller;
  std::vector<SiteGroupRow> rows = Rows({{"https://www.youtube.com/a"},
                                         {"https://www.youtube.com/b"},
                                         {"https://www.youtube.com/c"}});
  rows[0].eligible = false;
  rows[1].exempt = true;
  const RowPlan plan = PlanRows(controller, DefaultSettings(), kSpace, rows);
  ASSERT_EQ(1u, plan.groups.size());
  EXPECT_EQ(Indices{2}, plan.groups[0].rows);
  EXPECT_EQ((Indices{0, 1}), plan.rest);
}

TEST(SiteGroupRowsTest, KeepsAnAutomaticGroupUntilOneTabIsLeft) {
  SiteGroupSettings settings = DefaultSettings();
  settings.threshold = 3;
  SiteGroupController controller;
  RowPlan plan = PlanRows(controller, settings, kSpace,
                          Rows({{"https://github.com/1"},
                                {"https://docs.github.com/2"},
                                {"https://github.com/3"}}));
  ASSERT_EQ(1u, plan.groups.size());
  EXPECT_TRUE(plan.groups[0].automatic());
  EXPECT_EQ("github.com", plan.groups[0].name);

  plan = PlanRows(controller, settings, kSpace,
                  Rows({{"https://github.com/1"}, {"https://github.com/3"}}));
  EXPECT_EQ(1u, plan.groups.size());
  plan =
      PlanRows(controller, settings, kSpace, Rows({{"https://github.com/1"}}));
  EXPECT_TRUE(plan.groups.empty());
}

}  // namespace
}  // namespace ahoi::site_groups
