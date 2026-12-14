// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_planner.h"

#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "base/strings/strcat.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace ahoi::site_groups {

std::string RegistrableDomainForHost(std::string_view host) {
  const GURL probe(base::StrCat({"http://", host, "/"}));
  if (!probe.is_valid() || probe.HostIsIPAddress()) {
    return std::string();
  }
  return net::registry_controlled_domains::GetDomainAndRegistry(
      probe, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

std::vector<SpacePlan> Plan(const std::vector<SiteGroupTab>& tabs,
                            const std::vector<SiteGroupRule>& rules,
                            int threshold,
                            const std::vector<AutoGroupId>& existing_auto) {
  std::vector<PlannerTab> planner_tabs;
  planner_tabs.reserve(tabs.size());
  for (const SiteGroupTab& tab : tabs) {
    planner_tabs.push_back(PlannerTab{
        .space_id = tab.space_id,
        .partition = tab.partition,
        .host = tab.eligible ? HostForUrl(tab.url) : std::nullopt,
        .eligible = tab.eligible,
        .exempt = tab.exempt,
    });
  }
  return PlanGroups(planner_tabs, rules, threshold, existing_auto,
                    &RegistrableDomainForHost);
}

}  // namespace ahoi::site_groups
