// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SETTINGS_SITE_GROUPS_SETTINGS_MODEL_H_
#define AHOI_BROWSER_UI_SETTINGS_SITE_GROUPS_SETTINGS_MODEL_H_

#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/ui/settings/link_routing_settings_model.h"
#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "base/values.h"

namespace ahoi::settings {

// What the "Website-Gruppen" card shows: labels, the switch, the threshold,
// the palette, the rules and the Workspaces a rule can be limited to.
base::DictValue BuildSiteGroupsState(
    const site_groups::SiteGroupSettings& settings,
    const std::vector<LinkRoutingWorkspace>& workspaces,
    bool enabled,
    bool can_change);

// Applies "setThreshold", "addRule", "updateRule", "removeRule", "moveRule" or
// "restoreBase" completely or not at all. Answers with an error name, which is
// empty on success (site_groups/site_group_edit.h).
std::string ApplySiteGroupsAction(site_groups::SiteGroupSettings& settings,
                                  std::string_view action,
                                  const base::DictValue& payload);

// The localized text for an error name.
std::string SiteGroupsErrorLabel(std::string_view error);

}  // namespace ahoi::settings

#endif  // AHOI_BROWSER_UI_SETTINGS_SITE_GROUPS_SETTINGS_MODEL_H_
