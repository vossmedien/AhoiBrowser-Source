// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_controller.h"

#include <string>
#include <string_view>
#include <utility>

namespace ahoi::site_groups {

SiteGroupController::SiteGroupController() = default;
SiteGroupController::~SiteGroupController() = default;

namespace {

// Threshold groups of `plans` as hysteresis input. Rule ids cannot contain ':'
// (IsRuleId), so the auto: prefix never collides with a rule group key.
std::vector<AutoGroupId> AutoGroupsOf(const std::vector<SpacePlan>& plans) {
  std::vector<AutoGroupId> groups;
  for (const SpacePlan& plan : plans) {
    for (const PlannedGroup& group : plan.groups) {
      if (!std::string_view(group.key).starts_with(kAutoGroupKeyPrefix)) {
        continue;
      }
      groups.push_back(
          AutoGroupId{plan.space_id, group.partition,
                      group.key.substr(kAutoGroupKeyPrefix.size())});
    }
  }
  return groups;
}

}  // namespace

void SiteGroupController::SetSettings(SiteGroupSettings settings) {
  settings_ = std::move(settings);
  if (settings_.threshold == kThresholdOff) {
    existing_auto_.clear();
  }
}

void SiteGroupController::ClearExistingAuto() {
  existing_auto_.clear();
}

std::vector<SpacePlan> SiteGroupController::Update(
    const std::vector<SiteGroupTab>& tabs) {
  std::vector<SpacePlan> plans =
      Plan(tabs, settings_.rules, settings_.threshold, existing_auto_);
  existing_auto_ = AutoGroupsOf(plans);
  return plans;
}

}  // namespace ahoi::site_groups
