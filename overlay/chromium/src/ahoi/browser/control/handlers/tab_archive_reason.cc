// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/tab_archive_reason.h"

#include "ahoi/browser/resource_policy/resource_policy_service.h"
#include "ahoi/browser/resource_policy/resource_policy_service_factory.h"
#include "ahoi/browser/resource_policy/resource_policy_types.h"
#include "chrome/browser/profiles/profile.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {

std::string ArchiveRefusalReason(tabs::TabInterface* tab) {
  if (!tab) {
    return "unknown-tab";
  }
  if (tab->IsActivated()) {
    return "active-tab";
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return "no-contents";
  }
  if (contents->IsLoading()) {
    return "loading";
  }
  auto* service = resource_policy::ResourcePolicyServiceFactory::GetForProfile(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!service) {
    return "resource-policy-unavailable";
  }
  const resource_policy::SleepBlockReason reason =
      service->GetTabStatus(tab).block_reason;
  if (reason == resource_policy::SleepBlockReason::kNone) {
    // The structure rules (temporary page, one workspace, whole split) refused.
    return "structure";
  }
  return std::string(resource_policy::ToString(reason));
}

}  // namespace ahoi::control
