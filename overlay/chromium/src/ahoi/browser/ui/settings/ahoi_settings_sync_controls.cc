// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The sync card of the settings page: its status line, labels and actions.
// Keeping it next to its own read model keeps the main settings handler
// focused on page lifecycle and shared message dispatch.

#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"

#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/sync_status_presentation.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/values.h"

namespace ahoi::settings {
namespace {

bool HasCallbackId(const base::ListValue& args) {
  return !args.empty() && args.front().is_string();
}

std::string Text(const char* de, const char* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

std::string SyncStatusLabel(sync::SyncStatusReason reason) {
  using Reason = sync::SyncStatusReason;
  switch (reason) {
    case Reason::kOff:
      return Text("Sync ist ausgeschaltet", "Sync is off");
    case Reason::kStoreOpening:
      return Text("Sync wird gestartet …", "Starting sync…");
    case Reason::kStoreIncompatible:
      return Text("Lokale Sync-Datenbank stammt aus einer älteren Testversion",
                  "Local sync database is from an older test version");
    case Reason::kStoreNewer:
      return Text(
          "Lokale Sync-Datenbank stammt aus einer neueren "
          "AhoiBrowser-Version",
          "Local sync database is from a newer AhoiBrowser version");
    case Reason::kStoreUnavailable:
      return Text("Lokale Sync-Datenbank kann nicht geöffnet werden",
                  "Local sync database cannot be opened");
    case Reason::kCloudKitNotConfigured:
      return Text(
          "Nur lokal · dieser Build ist ohne iCloud-Berechtigung "
          "signiert",
          "Local only · this build is signed without iCloud access");
    case Reason::kAccountTransition:
      return Text("iCloud-Accountwechsel benötigt Bestätigung",
                  "iCloud account change needs confirmation");
    case Reason::kZoneRecovery:
      return Text("Sync-Zone benötigt Wiederherstellung",
                  "Sync zone needs recovery");
    case Reason::kICloudAccountUnavailable:
      return Text(
          "Nur lokal · auf diesem Mac ist kein iCloud-Account "
          "angemeldet",
          "Local only · no iCloud account is signed in on this Mac");
    case Reason::kWaitingForKey:
      return Text("Warten auf den gemeinsamen iCloud-Schlüssel",
                  "Waiting for the shared iCloud key");
    case Reason::kKeySetupInProgress:
      return Text("Sync-Verbindung wird eingerichtet",
                  "Setting up the sync connection");
    case Reason::kKeySetupInterrupted:
      return Text("Sync-Einrichtung unterbrochen", "Sync setup interrupted");
    case Reason::kCloudKitUnavailable:
      return Text("Nur lokal · CloudKit nicht verfügbar",
                  "Local only · CloudKit unavailable");
    case Reason::kSharedTabsStoreError:
      return Text("Tabs dieses Macs werden nicht synchronisiert",
                  "This Mac's tabs are not syncing");
    case Reason::kRetryScheduled:
      return Text("Neuer Sync-Versuch geplant", "Sync retry scheduled");
    case Reason::kChangesPending:
      return Text("Änderungen warten auf Abgleich",
                  "Changes are waiting to sync");
    case Reason::kReady:
      return Text("Synchronisiert und bereit", "Synced and ready");
  }
  return {};
}

sync::SyncStatusPresentation CurrentSyncStatusPresentation(
    const sync::ProfileSyncService* service) {
  // Bundle configuration only; reading it does not create a provider.
  return sync::DescribeSyncStatus(
      service ? service->transport_status() : sync::SyncTransportStatus(),
      sync::CloudKitSyncConfigurationMac::FromMainBundle().has_value(),
      service ? service->shared_tab_sync_state().issue
              : sync::SharedTabSyncIssue::kNone);
}

std::string ExtensionResultLabel(sync::ExtensionRestoreDisposition result) {
  switch (result) {
    case sync::ExtensionRestoreDisposition::kApplied:
      return Text("Übernommen", "Applied");
    case sync::ExtensionRestoreDisposition::kNeedsConfirmation:
      return Text("Bestätigung nötig", "Confirmation required");
    case sync::ExtensionRestoreDisposition::kPending:
      return Text("Wird vorbereitet", "Pending");
    case sync::ExtensionRestoreDisposition::kBlockedByPolicy:
      return Text("Durch Richtlinie gesperrt", "Blocked by policy");
    case sync::ExtensionRestoreDisposition::kUnsupported:
      return Text("Separat einrichten", "Set up separately");
    case sync::ExtensionRestoreDisposition::kFailed:
      return Text("Fehlgeschlagen", "Failed");
    case sync::ExtensionRestoreDisposition::kCancelled:
      return Text("Abgebrochen", "Cancelled");
  }
  return {};
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildSyncControlsStatus(
    std::string_view action) const {
  base::DictValue result;
  result.Set("action", std::string(action));
  base::DictValue labels;
  // #109: the sync card's own disclosure, so "Erweitert" stays unique.
  labels.Set("details", Text("Sync-Optionen", "Sync options"));
  labels.Set("syncNow", Text("Jetzt synchronisieren", "Sync now"));
  labels.Set("retryKey",
             Text("Verbindung erneut prüfen", "Check connection again"));
  labels.Set("extensions", Text("Erweiterungen", "Extensions"));
  labels.Set("extensionSetup",
             Text("Erweiterungen synchronisieren", "Sync extensions"));
  labels.Set("extensionSettings", Text("Unterstützte Erweiterungsoptionen",
                                       "Supported extension settings"));
  labels.Set("extensionSettingsHint",
             Text("Nur geprüfte Optionen; unbekannte Daten bleiben lokal.",
                  "Only reviewed options; unknown data stays local."));
  labels.Set("bookmarks", Text("Lesezeichen", "Bookmarks"));
  labels.Set("bookmarkConsentHint",
             Text("Lesezeichen und Ordner dieses Profils werden mit deinen "
                  "Ahoi-Geräten zusammengeführt. Diese Freigabe schaltet "
                  "Ahoi Sync nicht selbst ein; lokale Lesezeichen bleiben "
                  "ohne sie nutzbar.",
                  "Bookmarks and folders in this profile merge with your "
                  "Ahoi devices. This approval does not turn on Ahoi Sync; "
                  "local bookmarks remain usable without it."));
  labels.Set("bookmarkStopHint",
             Text("Neue Übertragungen stoppen; lokale Lesezeichen und "
                  "bereits übertragene Daten bleiben erhalten.",
                  "Stop new transfers; local bookmarks and previously "
                  "transferred data remain available."));
  labels.Set("approveBookmarks",
             Text("Lesezeichen-Sync freigeben", "Approve bookmark sync"));
  labels.Set("stopBookmarks",
             Text("Lesezeichen-Sync stoppen", "Stop bookmark sync"));
  labels.Set("retryExtension", Text("Erneut versuchen", "Try again"));
  labels.Set("reviewExtension", Text("Einrichten…", "Set up…"));
  labels.Set("recovery", Text("Sync-Wiederherstellung", "Sync recovery"));
  labels.Set("accountRecoveryHint",
             Text("Wähle bewusst, ob lokale Änderungen mit dem aktuellen "
                  "iCloud-Account zusammengeführt werden.",
                  "Choose whether to merge local changes into the current "
                  "iCloud account."));
  labels.Set("uploadLocal", Text("Lokale Daten weiter hochladen",
                                 "Continue uploading local data"));
  labels.Set("withoutUpload", Text("Ohne lokalen Upload fortfahren",
                                   "Continue without local upload"));
  labels.Set("recoverZone",
             Text("Sync-Zone wiederherstellen", "Recover sync zone"));
  labels.Set("retainLocalStore",
             Text("Sync-Datenbank neu anlegen", "Create a new sync database"));
  labels.Set("retainLocalStoreHint",
             Text("Die alte Datei bleibt unverändert unter „Ahoi Sync/"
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
        bookmark_issue = Text(
            "Abgleich pausiert: prüfe nicht übertragbare Adressen oder "
            "Metadaten in der Lesezeichenverwaltung.",
            "Sync paused: check unsupported addresses or metadata in "
            "Bookmark Manager.");
        break;
      case sync::ProfileSyncService::BookmarkSyncIssue::kReconciliationFailed:
        bookmark_issue = Text(
            "Lokaler Abgleich nicht bestätigt; Änderungen bleiben erhalten "
            "und werden erneut geprüft.",
            "Local reconciliation is unconfirmed; changes are preserved "
            "and will be retried.");
        break;
      case sync::ProfileSyncService::BookmarkSyncIssue::kAuthorizationChanged:
        bookmark_issue = Text(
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

}  // namespace ahoi::settings
