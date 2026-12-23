// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_ROWS_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_ROWS_H_

#include <cstddef>
#include <string>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_controller.h"
#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "base/containers/span.h"
#include "url/gurl.h"

namespace ahoi::site_groups {

// One row of the open tabs as the sidebar shows it: a tab, or a split with one
// page per pane.
struct SiteGroupRow {
  SiteGroupRow();
  SiteGroupRow(SiteGroupRow&&);
  SiteGroupRow& operator=(SiteGroupRow&&);
  ~SiteGroupRow();

  std::vector<GURL> pages;
  // False for a folder of native tabs and everything else the feature leaves
  // alone.
  bool eligible = true;
  // SG-O3: the user dragged the tab out of its group.
  bool exempt = false;
};

struct RowGroup {
  // Rule id, or "auto:<domain>".
  std::string key;
  std::string name;
  std::string color;
  // Tabs, not rows: a split counts every pane.
  std::size_t tab_count = 0;
  // Indices of the rows, ascending.
  std::vector<std::size_t> rows;

  bool automatic() const { return key.starts_with(kAutoGroupKeyPrefix); }
};

struct RowPlan {
  RowPlan();
  RowPlan(RowPlan&&);
  RowPlan& operator=(RowPlan&&);
  ~RowPlan();

  std::vector<RowGroup> groups;
  // Rows outside every group, ascending.
  std::vector<std::size_t> rest;
};

// Groups the rows of one space. A split joins a group only as a whole, that is
// when all its pages belong to the same group (SG-P3). `controller` keeps the
// automatic groups of this space from one call to the next (SG-T3).
RowPlan PlanRows(SiteGroupController& controller,
                 const SiteGroupSettings& settings,
                 const std::string& space_id,
                 base::span<const SiteGroupRow> rows);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_ROWS_H_
