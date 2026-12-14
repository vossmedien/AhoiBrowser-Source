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
#include "ahoi/browser/sync/sync_status_presentation.h"
#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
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

std::string SyncStatusLabel(sync::SyncStatusReason reason) {
  const bool german = base::i18n::GetConfiguredLocale().starts_with("de");
  const auto text = [german](const char* de, const char* en) {
    return std::string(german ? de : en);
  };
  using Reason = sync::SyncStatusReason;
  switch (reason) {
    case Reason::kOff:
      return text("Sync ist ausgeschaltet", "Sync is off");
    case Reason::kStoreOpening:
      return text("Sync wird gestartet …", "Starting sync…");
    case Reason::kStoreIncompatible:
      return text("Lokale Sync-Datenbank stammt aus einer älteren Testversion",
                  "Local sync database is from an older test version");
    case Reason::kStoreNewer:
      return text("Lokale Sync-Datenbank stammt aus einer neueren "
                  "AhoiBrowser-Version",
                  "Local sync database is from a newer AhoiBrowser version");
    case Reason::kStoreUnavailable:
      return text("Lokale Sync-Datenbank kann nicht geöffnet werden",
                  "Local sync database cannot be opened");
    case Reason::kCloudKitNotConfigured:
      return text("Nur lokal · dieser Build ist ohne iCloud-Berechtigung "
                  "signiert",
                  "Local only · this build is signed without iCloud access");
    case Reason::kAccountTransition:
      return text("iCloud-Accountwechsel benötigt Bestätigung",
                  "iCloud account change needs confirmation");
    case Reason::kZoneRecovery:
      return text("Sync-Zone benötigt Wiederherstellung",
                  "Sync zone needs recovery");
    case Reason::kICloudAccountUnavailable:
      return text("Nur lokal · auf diesem Mac ist kein iCloud-Account "
                  "angemeldet",
                  "Local only · no iCloud account is signed in on this Mac");
    case Reason::kWaitingForKey:
      return text("Warten auf den gemeinsamen iCloud-Schlüssel",
                  "Waiting for the shared iCloud key");
    case Reason::kKeySetupInProgress:
      return text("Sync-Verbindung wird eingerichtet",
                  "Setting up the sync connection");
    case Reason::kKeySetupInterrupted:
      return text("Sync-Einrichtung unterbrochen", "Sync setup interrupted");
    case Reason::kCloudKitUnavailable:
      return text("Nur lokal · CloudKit nicht verfügbar",
                  "Local only · CloudKit unavailable");
    case Reason::kRetryScheduled:
      return text("Neuer Sync-Versuch geplant", "Sync retry scheduled");
    case Reason::kChangesPending:
      return text("Änderungen warten auf Abgleich",
                  "Changes are waiting to sync");
    case Reason::kReady:
      return text("Synchronisiert und bereit", "Synced and ready");
  }
  return {};
}

sync::SyncStatusPresentation CurrentSyncStatusPresentation(
    const sync::ProfileSyncService* service) {
  // Bundle configuration only; reading it does not create a provider.
  return sync::DescribeSyncStatus(
      service ? service->transport_status() : sync::SyncTransportStatus(),
      sync::CloudKitSyncConfigurationMac::FromMainBundle().has_value());
}

std::string ExtensionResultLabel(sync::ExtensionRestoreDisposition result) {
  const bool german = base::i18n::GetConfiguredLocale().starts_with("de");
  switch (result) {
    case sync::ExtensionRestoreDisposition::kApplied:
      return german ? "Übernommen" : "Applied";
    case sync::ExtensionRestoreDisposition::kNeedsConfirmation:
      return german ? "Bestätigung nötig" : "Confirmation required";
    case sync::ExtensionRestoreDisposition::kPending:
      return german ? "Wird vorbereitet" : "Pending";
    case sync::ExtensionRestoreDisposition::kBlockedByPolicy:
      return german ? "Durch Richtlinie gesperrt" : "Blocked by policy";
    case sync::ExtensionRestoreDisposition::kUnsupported:
      return german ? "Separat einrichten" : "Set up separately";
    case sync::ExtensionRestoreDisposition::kFailed:
      return german ? "Fehlgeschlagen" : "Failed";
    case sync::ExtensionRestoreDisposition::kCancelled:
      return german ? "Abgebrochen" : "Cancelled";
  }
  return {};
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

base::DictValue AhoiSettingsHandler::BuildSyncControlsStatus(
    std::string_view action) const {
  base::DictValue result;
  result.Set("action", std::string(action));
  const bool german = base::i18n::GetConfiguredLocale().starts_with("de");
  const auto text = [german](const char* de, const char* en) {
    return std::string(german ? de : en);
  };
  base::DictValue labels;
  // #109: the sync card's own disclosure, so "Erweitert" stays unique.
  labels.Set("details", text("Sync-Optionen", "Sync options"));
  labels.Set("syncNow", text("Jetzt synchronisieren", "Sync now"));
  labels.Set("retryKey",
             text("Verbindung erneut prüfen", "Check connection again"));
  labels.Set("extensions", text("Erweiterungen", "Extensions"));
  labels.Set("extensionSetup",
             text("Erweiterungen synchronisieren", "Sync extensions"));
  labels.Set("extensionSettings", text("Unterstützte Erweiterungsoptionen",
                                       "Supported extension settings"));
  labels.Set("extensionSettingsHint",
             text("Nur geprüfte Optionen; unbekannte Daten bleiben lokal.",
                  "Only reviewed options; unknown data stays local."));
  labels.Set("bookmarks", text("Lesezeichen", "Bookmarks"));
  labels.Set("bookmarkConsentHint",
             text("Lesezeichen und Ordner dieses Profils werden mit deinen "
                  "Ahoi-Geräten zusammengeführt. Diese Freigabe schaltet "
                  "Ahoi Sync nicht selbst ein; lokale Lesezeichen bleiben "
                  "ohne sie nutzbar.",
                  "Bookmarks and folders in this profile merge with your "
                  "Ahoi devices. This approval does not turn on Ahoi Sync; "
                  "local bookmarks remain usable without it."));
  labels.Set("bookmarkStopHint",
             text("Neue Übertragungen stoppen; lokale Lesezeichen und "
                  "bereits übertragene Daten bleiben erhalten.",
                  "Stop new transfers; local bookmarks and previously "
                  "transferred data remain available."));
  labels.Set("approveBookmarks",
             text("Lesezeichen-Sync freigeben", "Approve bookmark sync"));
  labels.Set("stopBookmarks",
             text("Lesezeichen-Sync stoppen", "Stop bookmark sync"));
  labels.Set("retryExtension", text("Erneut versuchen", "Try again"));
  labels.Set("reviewExtension", text("Einrichten…", "Set up…"));
  labels.Set("recovery", text("Sync-Wiederherstellung", "Sync recovery"));
  labels.Set("accountRecoveryHint",
             text("Wähle bewusst, ob lokale Änderungen mit dem aktuellen "
                  "iCloud-Account zusammengeführt werden.",
                  "Choose whether to merge local changes into the current "
                  "iCloud account."));
  labels.Set("uploadLocal", text("Lokale Daten weiter hochladen",
                                 "Continue uploading local data"));
  labels.Set("withoutUpload", text("Ohne lokalen Upload fortfahren",
                                   "Continue without local upload"));
  labels.Set("recoverZone",
             text("Sync-Zone wiederherstellen", "Recover sync zone"));
  labels.Set("retainLocalStore",
             text("Sync-Datenbank neu anlegen", "Create a new sync database"));
  labels.Set("retainLocalStoreHint",
             text("Die alte Datei bleibt unverändert unter „Ahoi Sync/"
                  "Retained“ erhalten. Arbeitsbereiche und Tabs dieses Macs "
                  "bleiben unberührt und werden neu erfasst.",
                  "The old file is kept unchanged under “Ahoi Sync/Retained”. "
                  "This Mac's workspaces and tabs stay untouched and are "
                  "captured again."));
  result.Set("labels", std::move(labels));

  const sync::SyncTransportStatus status =
      sync_service_ ? sync_service_->transport_status()
                    : sync::SyncTransportStatus();
  const sync::SyncStatusPresentation presentation =
      CurrentSyncStatusPresentation(sync_service_);
  result.Set("statusLabel", SyncStatusLabel(presentation.reason));
  result.Set("syncEnabled", status.enabled);
  result.Set("providerAvailable", status.provider_available);
  result.Set("keySetupIssue", status.key_setup_issue);
  result.Set("localStoreIssue", status.local_store_issue);
  result.Set("accountTransitionPending", status.account_transition_pending);
  result.Set("zoneRecoveryPending", status.zone_recovery_pending);
  result.Set("canSyncNow", sync_service_ && presentation.can_sync_now);
  result.Set("canRetryKey", sync_service_ && presentation.can_retry_key);
  result.Set("canRetainLocalStore",
             sync_service_ && presentation.can_retain_local_store);
  result.Set("canChangeExtensionConsent", sync_service_ != nullptr);
  result.Set("extensionSetupEnabled",
             sync_service_ && sync_service_->extension_setup_sync_enabled());
  result.Set("extensionSettingsEnabled",
             sync_service_ && sync_service_->extension_settings_sync_enabled());
  result.Set("bookmarkSyncEnabled",
             sync_service_ && sync_service_->bookmark_sync_enabled());
  result.Set("canChangeBookmarkConsent", sync_service_ != nullptr);
  std::string bookmark_issue;
  if (sync_service_) {
    switch (sync_service_->bookmark_sync_issue()) {
      case sync::ProfileSyncService::BookmarkSyncIssue::kNone:
        break;
      case sync::ProfileSyncService::BookmarkSyncIssue::kUnsupportedLocalData:
        bookmark_issue = text(
            "Abgleich pausiert: prüfe nicht übertragbare Adressen oder "
            "Metadaten in der Lesezeichenverwaltung.",
            "Sync paused: check unsupported addresses or metadata in "
            "Bookmark Manager.");
        break;
      case sync::ProfileSyncService::BookmarkSyncIssue::kReconciliationFailed:
        bookmark_issue = text(
            "Lokaler Abgleich nicht bestätigt; Änderungen bleiben erhalten "
            "und werden erneut geprüft.",
            "Local reconciliation is unconfirmed; changes are preserved "
            "and will be retried.");
        break;
      case sync::ProfileSyncService::BookmarkSyncIssue::kAuthorizationChanged:
        bookmark_issue = text(
            "Konto oder Freigabe geändert; ältere Antworten werden nicht "
            "mehr angewendet.",
            "Account or consent changed; old responses will not be applied.");
        break;
    }
  }
  result.Set("bookmarkIssueLabel", std::move(bookmark_issue));
  base::ListValue extensions;
  if (sync_service_) {
    for (const auto& [id, restore] : sync_service_->extension_setup_results()) {
      base::DictValue item;
      item.Set("id", id);
      item.Set("status", ExtensionResultLabel(restore.disposition));
      item.Set("canRetry",
               status.enabled &&
                   sync_service_->extension_setup_sync_enabled() &&
                   (restore.disposition ==
                        sync::ExtensionRestoreDisposition::kNeedsConfirmation ||
                    restore.disposition ==
                        sync::ExtensionRestoreDisposition::kFailed ||
                    restore.disposition ==
                        sync::ExtensionRestoreDisposition::kCancelled));
      item.Set("needsConfirmation",
               restore.disposition ==
                   sync::ExtensionRestoreDisposition::kNeedsConfirmation);
      extensions.Append(std::move(item));
    }
  }
  result.Set("extensionResults", std::move(extensions));
  return result;
}

void AhoiSettingsHandler::ResolveSyncControlsStatus(base::Value callback_id,
                                                    std::string_view action) {
  ResolveJavascriptCallback(callback_id,
                            base::Value(BuildSyncControlsStatus(action)));
}

void AhoiSettingsHandler::PushSyncControlsStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-sync-controls-status-changed",
                    base::Value(BuildSyncControlsStatus({})));
}

void AhoiSettingsHandler::HandleGetSyncControlsStatus(
    const base::ListValue& args) {
  if (args.size() != 1u || !HasCallbackId(args) ||
      args.front().GetString().empty() || !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  ResolveSyncControlsStatus(args.front().Clone(), {});
}

void AhoiSettingsHandler::HandleSyncControlAction(const base::ListValue& args) {
  if (!HasCallbackId(args) || args.front().GetString().empty() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() < 2u || args.size() > 3u || !args[1].is_string()) {
    ResolveSyncControlsStatus(args.front().Clone(), "blocked");
    return;
  }
  const std::string& action = args[1].GetString();
  const sync::SyncTransportStatus status =
      sync_service_ ? sync_service_->transport_status()
                    : sync::SyncTransportStatus();
  const sync::SyncStatusPresentation presentation =
      CurrentSyncStatusPresentation(sync_service_);
  bool accepted = false;
  if (sync_service_ && action == "syncNow" && args.size() == 2u &&
      presentation.can_sync_now) {
    sync_service_->SyncNowFromUser();
    accepted = true;
  } else if (sync_service_ && action == "retryKey" && args.size() == 2u &&
             presentation.can_retry_key) {
    sync_service_->RetrySyncKeySetup();
    accepted = true;
  } else if (sync_service_ && action == "retainLocalStore" &&
             args.size() == 2u && presentation.can_retain_local_store) {
    sync_service_->RetainIncompatibleLocalStore();
    accepted = true;
  } else if (sync_service_ && action == "extensionSetup" && args.size() == 3u &&
             args[2].is_bool()) {
    accepted = sync_service_->SetExtensionSetupSyncEnabled(args[2].GetBool());
  } else if (sync_service_ && action == "extensionSettings" &&
             args.size() == 3u && args[2].is_bool()) {
    accepted =
        sync_service_->SetExtensionSettingsSyncEnabled(args[2].GetBool());
  } else if (sync_service_ && action == "bookmarkSync" && args.size() == 3u &&
             args[2].is_bool()) {
    accepted = sync_service_->SetBookmarkSyncEnabled(args[2].GetBool());
  } else if (sync_service_ && action == "retryExtension" && args.size() == 3u &&
             args[2].is_string()) {
    accepted = sync_service_->RetryExtensionSetup(args[2].GetString());
  } else if (sync_service_ && action == "confirmAccount" && args.size() == 3u &&
             args[2].is_bool() && status.account_transition_pending) {
    sync_service_->ConfirmCloudKitAccountTransition(args[2].GetBool());
    accepted = true;
  } else if (sync_service_ && action == "recoverZone" && args.size() == 2u &&
             status.zone_recovery_pending) {
    sync_service_->ConfirmCloudKitZoneRecovery();
    accepted = true;
  }
  ResolveSyncControlsStatus(args.front().Clone(),
                            accepted ? "requested" : "blocked");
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
                 ? (base::i18n::GetConfiguredLocale().starts_with("de")
                        ? "Sync ist ausgeschaltet"
                        : "Sync is off")
                 : "");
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
