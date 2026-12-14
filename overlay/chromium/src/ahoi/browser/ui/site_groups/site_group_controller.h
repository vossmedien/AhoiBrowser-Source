// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CONTROLLER_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CONTROLLER_H_

#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "ahoi/browser/ui/site_groups/site_group_planner.h"

namespace ahoi::site_groups {

// Desktop SITEGROUPS automation state (T3): the tab input of one window, the
// SG-T3 hysteresis of its automatic groups and the planner call. Deliberately
// free of chrome/ includes and singletons so it stays unit-testable; the window
// owner only supplies SiteGroupTab records and applies the returned plan.
class SiteGroupController {
 public:
  // D1 defaults (base set, threshold off) and no hysteresis until the owner
  // hands over the stored settings from site_group_prefs. Out of line because
  // the members are non-trivial (chromium-style).
  SiteGroupController();
  ~SiteGroupController();

  SiteGroupController(const SiteGroupController&) = delete;
  SiteGroupController& operator=(const SiteGroupController&) = delete;

  // New snapshot from the profile prefs. Turning the threshold off dissolves
  // the automatic groups of the last pass (SG-O4).
  void SetSettings(SiteGroupSettings settings);

  // The automatic groups the last Update() planned, as (space, partition,
  // domain) for the next pass' hysteresis. Empty after a threshold-off pass.
  const std::vector<AutoGroupId>& existing_auto() const {
    return existing_auto_;
  }
  // Drops the hysteresis, e.g. after a discarded plan or a session restore.
  void ClearExistingAuto();

  // Plans `tabs` in strip order for the current settings. Spaces appear in the
  // order of their first eligible tab; groups and ungrouped tabs follow the
  // PlanGroups order (SG-O1, SG-O2). Returned tab indices are indices into
  // `tabs`, so excluded tabs keep the strip mapping intact.
  std::vector<SpacePlan> Update(const std::vector<SiteGroupTab>& tabs);

 private:
  SiteGroupSettings settings_ = DefaultSettings();
  std::vector<AutoGroupId> existing_auto_;
};

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CONTROLLER_H_
