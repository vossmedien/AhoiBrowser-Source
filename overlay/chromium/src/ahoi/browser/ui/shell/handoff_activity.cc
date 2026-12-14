// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/handoff_activity.h"

#include "ahoi/browser/navigation/link_routing.h"

namespace ahoi::handoff {

bool IsHandoffWebUrl(const GURL& url) {
  return navigation::IsRoutableUrl(url) && !url.has_username() &&
         !url.has_password();
}

std::optional<TabTarget> ResolveTabActivity(const TabActivity& activity) {
  if (activity.activity_type != kTabActivityType) {
    return std::nullopt;
  }
  if (activity.version != kTabContractVersion) {
    // Unknown contract: only the system's webpageURL is understood.
    if (!IsHandoffWebUrl(activity.webpage_url)) {
      return std::nullopt;
    }
    return TabTarget{.url = activity.webpage_url};
  }
  if (!activity.url) {
    return std::nullopt;
  }
  const GURL url(*activity.url);
  if (!IsHandoffWebUrl(url) ||
      (!activity.webpage_url.is_empty() && url != activity.webpage_url)) {
    return std::nullopt;
  }
  TabTarget target{.url = url};
  if (activity.workspace_id) {
    const base::Uuid id = base::Uuid::ParseLowercase(*activity.workspace_id);
    if (id.is_valid()) {
      target.workspace_hint = id;
    }
  }
  return target;
}

}  // namespace ahoi::handoff
