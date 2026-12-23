// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"

#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_service.h"
#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"

namespace ahoi::settings {
namespace {

const char* PrerequisiteName(
    sync::ProfileSyncService::RemoteControlPrerequisite prerequisite) {
  using Prerequisite = sync::ProfileSyncService::RemoteControlPrerequisite;
  switch (prerequisite) {
    case Prerequisite::kReady:
      return "ready";
    case Prerequisite::kSyncDisabled:
      return "syncDisabled";
    case Prerequisite::kTransportUnavailable:
      return "transportUnavailable";
    case Prerequisite::kRecoveryPending:
      return "recoveryPending";
    case Prerequisite::kApprovedDeviceRequired:
      return "approvedDeviceRequired";
  }
  return "transportUnavailable";
}

bool HasCallbackId(const base::ListValue& args) {
  return !args.empty() && args.front().is_string();
}

std::string Text(const char* de, const char* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}


}  // namespace

AhoiSettingsHandler::AhoiSettingsHandler(Profile* profile)
    : profile_(profile),
      sync_service_(sync::ProfileSyncServiceFactory::GetForProfile(profile_)) {}

AhoiSettingsHandler::~AhoiSettingsHandler() {
  // A closed editor never leaves Ahoi's shortcuts paused.
  SetShortcutRecording(false);
  if (portable_import_lease_) {
    portable_import_lease_->store(false, std::memory_order_release);
  }
  if (portable_file_dialog_) {
    portable_file_dialog_->ListenerDestroyed();
  }
  bookmark_status_subscription_ = {};
  if (sync_service_ && observing_sync_service_) {
    sync_service_->RemoveObserver(this);
  }
}

void AhoiSettingsHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "ahoiResetSidebarDensity",
      base::BindRepeating(&AhoiSettingsHandler::HandleResetSidebarDensity,
                          base::Unretained(this)));
  if (sync_service_ && !observing_sync_service_) {
    observing_sync_service_ = true;
    sync_service_->AddObserver(this);
    bookmark_status_subscription_ = sync_service_->ObserveBookmarkSync(
        base::BindRepeating(&AhoiSettingsHandler::PushSyncControlsStatus,
                            base::Unretained(this)));
  }
  web_ui()->RegisterMessageCallback(
      "ahoiGetBrowserSettingsSyncStatus",
      base::BindRepeating(
          &AhoiSettingsHandler::HandleGetBrowserSettingsSyncStatus,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetBrowserSettingsSyncEnabled",
      base::BindRepeating(
          &AhoiSettingsHandler::HandleSetBrowserSettingsSyncEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetSyncControlsStatus",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetSyncControlsStatus,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSyncControlAction",
      base::BindRepeating(&AhoiSettingsHandler::HandleSyncControlAction,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetRemoteControlStatus",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetRemoteControlStatus,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetRemoteControlEnabled",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetRemoteControlEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiApproveRemoteControlDevice",
      base::BindRepeating(
          &AhoiSettingsHandler::HandleApproveRemoteControlDevice,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiRevokeRemoteControlDevice",
      base::BindRepeating(&AhoiSettingsHandler::HandleRevokeRemoteControlDevice,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetPortableExportOptions",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetPortableExportOptions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiPreparePortableExport",
      base::BindRepeating(&AhoiSettingsHandler::HandlePreparePortableExport,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSavePortableExport",
      base::BindRepeating(&AhoiSettingsHandler::HandleSavePortableExport,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiOpenPortableImport",
      base::BindRepeating(&AhoiSettingsHandler::HandleOpenPortableImport,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiCommitPortableImport",
      base::BindRepeating(&AhoiSettingsHandler::HandleCommitPortableImport,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetSiteGroups",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetSiteGroups,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSiteGroupsAction",
      base::BindRepeating(&AhoiSettingsHandler::HandleSiteGroupsAction,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetLinkRouting",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetLinkRouting,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiLinkRoutingAction",
      base::BindRepeating(&AhoiSettingsHandler::HandleLinkRoutingAction,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiResolveLinkRoutingExample",
      base::BindRepeating(
          &AhoiSettingsHandler::HandleResolveLinkRoutingExample,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetUboStatus",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetUboStatus,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiRestoreUbo",
      base::BindRepeating(&AhoiSettingsHandler::HandleRestoreUbo,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetPeekSettings",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetPeekSettings,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetPeekSetting",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetPeekSetting,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetViewSwitches",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetViewSwitches,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetViewSwitch",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetViewSwitch,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetBackgroundMotion",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetBackgroundMotion,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetBackgroundMotion",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetBackgroundMotion,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetQuickAnswerSettings",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetQuickAnswerSettings,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetQuickAnswerSetting",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetQuickAnswerSetting,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetMediaHandoffSites",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetMediaHandoffSites,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiRemoveMediaHandoffSite",
      base::BindRepeating(&AhoiSettingsHandler::HandleRemoveMediaHandoffSite,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiGetShortcuts",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetShortcuts,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiShortcutAction",
      base::BindRepeating(&AhoiSettingsHandler::HandleShortcutAction,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetShortcutRecording",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetShortcutRecording,
                          base::Unretained(this)));
  // Local browser control endpoint (ahoi_settings_control.cc).
  web_ui()->RegisterMessageCallback(
      "ahoiGetControlStatus",
      base::BindRepeating(&AhoiSettingsHandler::HandleGetControlStatus,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetControlEnabled",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetControlEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetControlSilentInstall",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetControlSilentInstall,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiRotateControlToken",
      base::BindRepeating(&AhoiSettingsHandler::HandleRotateControlToken,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiSetControlScope",
      base::BindRepeating(&AhoiSettingsHandler::HandleSetControlScope,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiRevokeControlToken",
      base::BindRepeating(&AhoiSettingsHandler::HandleRevokeControlToken,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiDisconnectControlClients",
      base::BindRepeating(&AhoiSettingsHandler::HandleDisconnectControlClients,
                          base::Unretained(this)));
}

void AhoiSettingsHandler::OnAhoiDeviceTabsChanged(
    const sync::DeviceTabsSnapshot& /*snapshot*/) {}

void AhoiSettingsHandler::OnAhoiSyncStatusChanged(
    const sync::SyncTransportStatus& /*status*/) {
  PushStatus({});
  PushBrowserSettingsSyncStatus();
  PushSyncControlsStatus();
}

// The status label also reflects the shared tab-tree issue (#131).
void AhoiSettingsHandler::OnAhoiSharedTabSyncStateChanged(
    const sync::SharedTabSyncState& /*state*/) {
  PushSyncControlsStatus();
}

void AhoiSettingsHandler::HandleResetSidebarDensity(
    const base::ListValue& args) {
  if (args.size() != 1 || !HasCallbackId(args) ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), base::Value(
      appearance::ResetSidebarDensity(*profile_->GetPrefs())));
}

bool AhoiSettingsHandler::IsAuthorizedSettingsPage() {
  if (!profile_ || profile_->IsOffTheRecord() ||
      !profile_->IsRegularProfile() || !profile_->AllowsBrowserWindows() ||
      !web_ui()) {
    return false;
  }
  content::WebContents* contents = web_ui()->GetWebContents();
  if (!contents || contents->GetBrowserContext() != profile_) {
    return false;
  }
  const GURL& url = contents->GetLastCommittedURL();
  return url.SchemeIs("chrome") && url.host() == "settings";
}

void AhoiSettingsHandler::ResolveBrowserSettingsSyncStatus(
    base::Value callback_id,
    std::string_view action) {
  ResolveJavascriptCallback(
      callback_id, base::Value(BuildBrowserSettingsSyncStatus(action)));
}

void AhoiSettingsHandler::PushBrowserSettingsSyncStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-browser-settings-sync-status-changed",
                    base::Value(BuildBrowserSettingsSyncStatus({})));
}

void AhoiSettingsHandler::HandleGetBrowserSettingsSyncStatus(
    const base::ListValue& args) {
  if (args.size() != 1u || !HasCallbackId(args) ||
      args.front().GetString().empty() || !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  ResolveBrowserSettingsSyncStatus(args.front().Clone(), {});
}

void AhoiSettingsHandler::HandleSetBrowserSettingsSyncEnabled(
    const base::ListValue& args) {
  if (!HasCallbackId(args) || args.front().GetString().empty() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() != 2u || !args[1].is_bool()) {
    ResolveBrowserSettingsSyncStatus(args.front().Clone(), "invalidRequest");
    return;
  }
  const bool enabled = args[1].GetBool();
  // This deliberate category action does not enable global Sync or bypass
  // the service's account, per-setting or transport authorization boundaries.
  const bool changed = sync_service_ &&
                       !sync_service_->supported_setting_ids().empty() &&
                       sync_service_->SetBrowserSettingsSyncEnabled(enabled);
  ResolveBrowserSettingsSyncStatus(
      args.front().Clone(),
      changed ? (enabled ? "enabled" : "disabled") : "blocked");
}

base::DictValue AhoiSettingsHandler::BuildRemoteControlStatus(
    std::string_view action) const {
  base::DictValue result;
  result.Set("action", std::string(action));
  // Bundle configuration is independent of a stopped transport. Reading it
  // does not create a provider, query an account or activate CloudKit.
  const auto configuration =
      sync::CloudKitSyncConfigurationMac::FromMainBundle();
  const bool configured = configuration && configuration->IsE2EKeyConfigured();
  result.Set("cloudKitAvailable", configured);
  result.Set("syncStatusLabel",
             configured && (!sync_service_ || !sync_service_->sync_enabled())
                 ? Text("Sync ist ausgeschaltet", "Sync is off")
                 : std::string());
  if (!sync_service_) {
    result.Set("prerequisite", "transportUnavailable");
    result.Set("syncEnabled", false);
    result.Set("canPair", false);
    result.Set("canEnable", false);
    result.Set("enabled", false);
    result.Set("approvedDeviceIds", base::ListValue());
    return result;
  }

  const auto prerequisite = sync_service_->remote_control_prerequisite();
  result.Set("prerequisite", PrerequisiteName(prerequisite));
  result.Set("syncEnabled", sync_service_->sync_enabled());
  result.Set("canPair", sync_service_->can_pair_remote_control_device());
  result.Set("canEnable",
             prerequisite ==
                 sync::ProfileSyncService::RemoteControlPrerequisite::kReady);
  result.Set("enabled", sync_service_->remote_control_enabled());
  base::ListValue approved_devices;
  for (const base::Uuid& device_id :
       sync_service_->approved_remote_control_devices()) {
    approved_devices.Append(device_id.AsLowercaseString());
  }
  result.Set("approvedDeviceIds", std::move(approved_devices));
  return result;
}

void AhoiSettingsHandler::ResolveStatus(base::Value callback_id,
                                        std::string_view action) {
  ResolveJavascriptCallback(callback_id,
                            base::Value(BuildRemoteControlStatus(action)));
}

void AhoiSettingsHandler::PushStatus(std::string_view action) {
  if (!IsJavascriptAllowed()) {
    return;
  }
  FireWebUIListener("ahoi-remote-control-status-changed",
                    base::Value(BuildRemoteControlStatus(action)));
}

void AhoiSettingsHandler::HandleGetRemoteControlStatus(
    const base::ListValue& args) {
  if (args.size() != 1u || !HasCallbackId(args)) {
    return;
  }
  AllowJavascript();
  ResolveStatus(args.front().Clone(), {});
}

void AhoiSettingsHandler::HandleSetRemoteControlEnabled(
    const base::ListValue& args) {
  if (args.size() != 2u || !HasCallbackId(args) || !args[1].is_bool()) {
    return;
  }
  AllowJavascript();
  const bool enabled = args[1].GetBool();
  const bool changed =
      sync_service_ && sync_service_->SetRemoteControlEnabled(enabled);
  ResolveStatus(args.front().Clone(),
                changed ? (enabled ? "enabled" : "disabled") : "blocked");
}

void AhoiSettingsHandler::HandleApproveRemoteControlDevice(
    const base::ListValue& args) {
  if (args.size() != 3u || !HasCallbackId(args) || !args[1].is_string() ||
      !args[2].is_string()) {
    return;
  }
  AllowJavascript();
  const base::Uuid device_id =
      base::Uuid::ParseCaseInsensitive(args[1].GetString());
  std::string public_key = args[2].GetString();
  base::TrimWhitespaceASCII(public_key, base::TRIM_ALL, &public_key);
  const bool approved = sync_service_ && device_id.is_valid() &&
                        sync_service_->ApproveRemoteControlDevice(
                            device_id, std::move(public_key));
  ResolveStatus(args.front().Clone(),
                approved ? "approved" : "invalidApproval");
}

void AhoiSettingsHandler::HandleRevokeRemoteControlDevice(
    const base::ListValue& args) {
  if (args.size() != 2u || !HasCallbackId(args) || !args[1].is_string()) {
    return;
  }
  AllowJavascript();
  const base::Uuid device_id =
      base::Uuid::ParseCaseInsensitive(args[1].GetString());
  if (!sync_service_ || !device_id.is_valid()) {
    ResolveStatus(args.front().Clone(), "invalidRevocation");
    return;
  }
  sync_service_->RevokeRemoteControlDevice(device_id);
  ResolveStatus(args.front().Clone(), "revoked");
}

}  // namespace ahoi::settings
