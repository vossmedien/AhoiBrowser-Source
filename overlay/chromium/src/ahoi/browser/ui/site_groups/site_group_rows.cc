// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_rows.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

#include "ahoi/browser/ui/site_groups/site_group_edit.h"
#include "ahoi/browser/ui/site_groups/site_group_planner.h"
#include "ahoi/browser/ui/site_groups/site_group_rules.h"

namespace ahoi::site_groups {
namespace {

// The group a page would join on its own; empty when there is none.
std::string KeyFor(const GURL& page,
                   const std::string& space_id,
                   const SiteGroupSettings& settings) {
  const std::optional<std::string> host = HostForUrl(page);
  if (!host) {
    return std::string();
  }
  if (const SiteGroupRule* rule = MatchRule(*host, space_id, settings.rules)) {
    return rule->id;
  }
  return std::string(kAutoGroupKeyPrefix) + RegistrableDomainForHost(*host);
}

}  // namespace

SiteGroupRow::SiteGroupRow() = default;
SiteGroupRow::SiteGroupRow(SiteGroupRow&&) = default;
SiteGroupRow& SiteGroupRow::operator=(SiteGroupRow&&) = default;
SiteGroupRow::~SiteGroupRow() = default;

RowPlan::RowPlan() = default;
RowPlan::RowPlan(RowPlan&&) = default;
RowPlan& RowPlan::operator=(RowPlan&&) = default;
RowPlan::~RowPlan() = default;

RowPlan PlanRows(SiteGroupController& controller,
                 const SiteGroupSettings& settings,
                 const std::string& space_id,
                 base::span<const SiteGroupRow> rows) {
  std::vector<SiteGroupTab> tabs;
  std::vector<std::size_t> row_of_tab;
  for (std::size_t index = 0; index < rows.size(); ++index) {
    const SiteGroupRow& row = rows[index];
    const bool together =
        !row.pages.empty() &&
        std::ranges::all_of(row.pages, [&](const GURL& page) {
          return KeyFor(page, space_id, settings) ==
                 KeyFor(row.pages.front(), space_id, settings);
        });
    for (const GURL& page : row.pages) {
      tabs.push_back({.url = page,
                      .space_id = space_id,
                      .eligible = row.eligible,
                      .exempt = row.exempt || !together});
      row_of_tab.push_back(index);
    }
  }

  RowPlan plan;
  std::vector<bool> grouped(rows.size(), false);
  controller.SetSettings(settings);
  for (const SpacePlan& space : controller.Update(tabs)) {
    for (const PlannedGroup& planned : space.groups) {
      RowGroup group;
      group.key = planned.key;
      group.tab_count = planned.tabs.size();
      if (group.automatic()) {
        group.name = planned.key.substr(kAutoGroupKeyPrefix.size());
        group.color = ColorForKey(group.name);
      } else {
        const auto rule =
            std::ranges::find(settings.rules, planned.key, &SiteGroupRule::id);
        if (rule == settings.rules.end()) {
          continue;
        }
        group.name = rule->name;
        group.color = rule->color;
      }
      for (const std::size_t tab : planned.tabs) {
        const std::size_t row = row_of_tab[tab];
        if (!grouped[row]) {
          grouped[row] = true;
          group.rows.push_back(row);
        }
      }
      plan.groups.push_back(std::move(group));
    }
  }
  for (std::size_t index = 0; index < rows.size(); ++index) {
    if (!grouped[index]) {
      plan.rest.push_back(index);
    }
  }
  return plan;
}

}  // namespace ahoi::site_groups
