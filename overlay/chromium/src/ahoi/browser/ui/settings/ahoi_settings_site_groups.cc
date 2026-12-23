// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "ahoi/browser/ui/settings/site_groups_settings_model.h"
#include "ahoi/browser/ui/site_groups/site_group_prefs.h"
#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// One list of rules for all Workspaces, also the separated ones: it lives in
// the main Profile, whichever Profile's settings page edits it (D2).

namespace ahoi::settings {

Profile* AhoiSettingsHandler::SiteGroupsProfile() const {
  Profile* const main_profile = session::GetLoadedMainProfile();
  return main_profile ? main_profile : profile_.get();
}

base::DictValue AhoiSettingsHandler::BuildSiteGroupsStatus(
    std::string_view error) const {
  const PrefService& prefs = *SiteGroupsProfile()->GetPrefs();
  base::DictValue status = BuildSiteGroupsState(
      site_groups::GetSiteGroupSettings(prefs), LinkRoutingWorkspaces(),
      site_groups::AreSiteGroupsEnabled(prefs),
      site_groups::CanChangeSiteGroups(prefs));
  status.Set("error", std::string(error));
  status.Set("errorLabel", SiteGroupsErrorLabel(error));
  return status;
}

void AhoiSettingsHandler::PushSiteGroupsStatus() {
  if (IsJavascriptAllowed() && IsAuthorizedSettingsPage()) {
    FireWebUIListener("ahoi-site-groups-changed",
                      base::Value(BuildSiteGroupsStatus({})));
  }
}

void AhoiSettingsHandler::HandleGetSiteGroups(const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  Profile* const profile = SiteGroupsProfile();
  // This page knows every Workspace, so it tidies up after deleted ones.
  std::set<std::string> spaces;
  for (const LinkRoutingWorkspace& workspace : LinkRoutingWorkspaces()) {
    spaces.insert(workspace.id.AsLowercaseString());
  }
  if (!spaces.empty()) {
    site_groups::ForgetCollapsedSiteGroups(*profile->GetPrefs(), spaces);
  }
  if (profile == profile_.get() && !site_groups_pref_registrar_.prefs()) {
    // Shows a change made in the sidebar without a reload.
    site_groups_pref_registrar_.Init(profile->GetPrefs());
    for (const char* const pref : {site_groups::kSiteGroupsEnabledPref,
                                   site_groups::kSiteGroupsSettingsPref}) {
      site_groups_pref_registrar_.Add(
          pref, base::BindRepeating(&AhoiSettingsHandler::PushSiteGroupsStatus,
                                    base::Unretained(this)));
    }
  }
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildSiteGroupsStatus({})));
}

void AhoiSettingsHandler::HandleSiteGroupsAction(const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  std::string error = "invalidRequest";
  if (args.size() == 3u && args[1].is_string() && args[2].is_dict()) {
    PrefService& prefs = *SiteGroupsProfile()->GetPrefs();
    const std::string& action = args[1].GetString();
    const base::DictValue& payload = args[2].GetDict();
    if (!site_groups::CanChangeSiteGroups(prefs)) {
      error = "managed";
    } else if (action == "setEnabled") {
      if (const std::optional<bool> enabled = payload.FindBool("enabled")) {
        prefs.SetBoolean(site_groups::kSiteGroupsEnabledPref, *enabled);
        error.clear();
      }
    } else {
      site_groups::SiteGroupSettings settings =
          site_groups::GetSiteGroupSettings(prefs);
      error = ApplySiteGroupsAction(settings, action, payload);
      if (error.empty()) {
        site_groups::SetSiteGroupSettings(prefs, settings);
      }
    }
  }
  ResolveJavascriptCallback(args.front(),
                            base::Value(BuildSiteGroupsStatus(error)));
}

}  // namespace ahoi::settings
