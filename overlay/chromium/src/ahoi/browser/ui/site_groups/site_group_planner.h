// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PLANNER_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PLANNER_H_

#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "url/gurl.h"

namespace ahoi::site_groups {

// Chromium entry point of the pure SITEGROUPS planner: URLs become canonical
// hosts (HostForUrl) and registrable domains come from
// net::registry_controlled_domains with INCLUDE_PRIVATE_REGISTRIES, so
// "alice.github.io" and "bob.github.io" stay separate sites (fixture T05) as
// they are separate sites for Chromium's own site isolation. Unknown
// registries ("localhost", intranet names) and IP literals have none.

struct SiteGroupTab {
  GURL url;
  std::string space_id;
  std::string partition;
  bool eligible = true;
  bool exempt = false;
};

std::string RegistrableDomainForHost(std::string_view host);

std::vector<SpacePlan> Plan(const std::vector<SiteGroupTab>& tabs,
                            const std::vector<SiteGroupRule>& rules,
                            int threshold,
                            const std::vector<AutoGroupId>& existing_auto);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_PLANNER_H_
