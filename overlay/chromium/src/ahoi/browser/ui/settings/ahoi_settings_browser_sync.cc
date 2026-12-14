// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Status projection for the settings-sync category. Keeping this read model
// next to its surface-specific operations keeps the main settings handler
// focused on page lifecycle and shared message dispatch.

#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"

#include <algorithm>
#include <string>
#include <vector>

#include "chrome/browser/profiles/profile.h"

namespace ahoi::settings {

base::DictValue AhoiSettingsHandler::BuildBrowserSettingsSyncStatus(
    std::string_view action) const {
  base::DictValue result;
  result.Set("action", std::string(action));
  const bool available =
      sync_service_ && profile_ && profile_->IsRegularProfile() &&
      !profile_->IsOffTheRecord() && profile_->AllowsBrowserWindows();
  const auto supported = available ? sync_service_->supported_setting_ids()
                                   : std::vector<std::string>();
  const auto permitted = available ? sync_service_->permitted_setting_ids()
                                   : std::vector<std::string>();
  int selected_count = 0;
  for (const std::string& id : supported) {
    if (std::ranges::contains(permitted, id)) {
      ++selected_count;
    }
  }
  const int supported_count = static_cast<int>(supported.size());
  result.Set("supportedCount", supported_count);
  result.Set("selectedCount", selected_count);
  result.Set("selection", selected_count == 0                 ? "none"
                          : selected_count == supported_count ? "all"
                                                              : "some");
  result.Set("canChange", available && supported_count > 0);
  result.Set("syncEnabled", available && sync_service_->sync_enabled());
  return result;
}

}  // namespace ahoi::settings
