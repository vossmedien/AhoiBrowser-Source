// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sync_status/sync_status_summary.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include "ahoi/browser/sync/sync_policy.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/utf_string_conversions.h"

namespace ahoi::sync_status {
namespace {

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

}  // namespace

std::u16string StatusText(sync::SyncStatusReason reason) {
  using Reason = sync::SyncStatusReason;
  switch (reason) {
    case Reason::kOff:
      return Text(u"Sync ist ausgeschaltet", u"Sync is off");
    case Reason::kStoreOpening:
      return Text(u"Sync wird gestartet …", u"Starting sync…");
    case Reason::kStoreIncompatible:
      return Text(u"Lokale Sync-Datenbank stammt aus einer älteren Testversion",
                  u"Local sync database is from an older test version");
    case Reason::kStoreNewer:
      return Text(
          u"Lokale Sync-Datenbank stammt aus einer neueren "
          u"AhoiBrowser-Version",
          u"Local sync database is from a newer AhoiBrowser version");
    case Reason::kStoreUnavailable:
      return Text(u"Lokale Sync-Datenbank kann nicht geöffnet werden",
                  u"Local sync database cannot be opened");
    case Reason::kCloudKitNotConfigured:
      return Text(
          u"Nur lokal · dieser Build ist ohne iCloud-Berechtigung "
          u"signiert",
          u"Local only · this build is signed without iCloud access");
    case Reason::kAccountTransition:
      return Text(u"iCloud-Accountwechsel benötigt Bestätigung",
                  u"iCloud account change needs confirmation");
    case Reason::kZoneRecovery:
      return Text(u"Sync-Zone benötigt Wiederherstellung",
                  u"Sync zone needs recovery");
    case Reason::kICloudAccountUnavailable:
      return Text(
          u"Nur lokal · auf diesem Mac ist kein iCloud-Account "
          u"angemeldet",
          u"Local only · no iCloud account is signed in on this Mac");
    case Reason::kWaitingForKey:
      return Text(u"Warten auf den gemeinsamen iCloud-Schlüssel",
                  u"Waiting for the shared iCloud key");
    case Reason::kKeySetupInProgress:
      return Text(u"Sync-Verbindung wird eingerichtet",
                  u"Setting up the sync connection");
    case Reason::kKeySetupInterrupted:
      return Text(u"Sync-Einrichtung unterbrochen", u"Sync setup interrupted");
    case Reason::kCloudKitUnavailable:
      return Text(u"Nur lokal · CloudKit nicht verfügbar",
                  u"Local only · CloudKit unavailable");
    case Reason::kSharedTabsStoreError:
      return Text(u"Tabs dieses Macs werden nicht synchronisiert",
                  u"This Mac's tabs are not syncing");
    case Reason::kRetryScheduled:
      return Text(u"Neuer Sync-Versuch geplant", u"Sync retry scheduled");
    case Reason::kChangesPending:
      return Text(u"Änderungen warten auf Abgleich",
                  u"Changes are waiting to sync");
    case Reason::kReady:
      return Text(u"Synchronisiert und bereit", u"Synced and ready");
  }
  return {};
}

Tone ToneFor(sync::SyncStatusReason reason) {
  using Reason = sync::SyncStatusReason;
  switch (reason) {
    case Reason::kOff:
      return Tone::kOff;
    case Reason::kReady:
      return Tone::kReady;
    case Reason::kStoreOpening:
    case Reason::kKeySetupInProgress:
    case Reason::kRetryScheduled:
    case Reason::kChangesPending:
      return Tone::kBusy;
    case Reason::kStoreIncompatible:
    case Reason::kStoreNewer:
    case Reason::kStoreUnavailable:
    case Reason::kCloudKitNotConfigured:
    case Reason::kAccountTransition:
    case Reason::kZoneRecovery:
    case Reason::kICloudAccountUnavailable:
    case Reason::kWaitingForKey:
    case Reason::kKeySetupInterrupted:
    case Reason::kCloudKitUnavailable:
    case Reason::kSharedTabsStoreError:
      return Tone::kAttention;
  }
}

std::vector<Device> DevicesToShow(const sync::DeviceTabsSnapshot& snapshot,
                                  const base::Uuid& local_device_id,
                                  base::Time now) {
  std::vector<Device> devices;
  for (const sync::DeviceRecord& record : snapshot.devices) {
    if (record.tombstone || record.retired) {
      continue;
    }
    Device device{.type = record.type,
                  .name = base::UTF8ToUTF16(record.display_name),
                  .is_this_device = record.id == local_device_id,
                  .online = record.id == local_device_id,
                  .last_seen = record.last_seen};
    for (const sync::DeviceSessionRecord& session : snapshot.sessions) {
      if (session.device_id != record.id || session.tombstone) {
        continue;
      }
      device.last_seen = std::max(device.last_seen, session.last_seen);
      device.online |=
          session.active &&
          session.last_seen >= now - sync::kRemoteSessionActionableAge;
    }
    if (device.online ||
        device.last_seen >= now - sync::kRemoteSessionVisibleAge) {
      devices.push_back(std::move(device));
    }
  }
  std::ranges::stable_sort(devices, std::ranges::greater(),
                           [](const Device& device) {
                             return std::tuple(device.is_this_device,
                                               device.online, device.last_seen);
                           });
  if (devices.size() > kMaxDevices) {
    devices.resize(kMaxDevices);
  }
  return devices;
}

}  // namespace ahoi::sync_status
