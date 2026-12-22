// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/profile_sync_backend.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>

#include "ahoi/browser/sync/device_tabs_service.h"
#include "ahoi/browser/sync/remote_command_security.h"
#include "ahoi/browser/sync/sync_payload_cryptor.h"
#include "ahoi/browser/sync/sync_policy.h"
#include "ahoi/browser/sync/sync_provider.h"
#include "ahoi/browser/sync/sync_pump.h"
#include "ahoi/browser/sync/sync_record_limits.h"
#include "ahoi/browser/sync/sync_store.h"
#include "ahoi/browser/sync/tab_tree_sync_adapter.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_MAC)
#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_key_bootstrap_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac.h"
#include "ahoi/browser/sync/keychain_sync_key_mac.h"
#endif
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "crypto/sha2.h"
#include "url/gurl.h"

namespace ahoi::sync {
namespace {

base::Uuid StableHistoryVisitId(const base::Uuid& device_id,
                                int64_t visit_id,
                                const std::string& url,
                                base::Time visit_time,
                                const std::string& transition) {
  std::string material = device_id.AsLowercaseString();
  material.push_back(':');
  if (visit_id > 0) {
    material.append(base::NumberToString(visit_id));
  } else {
    material.append(url);
    material.push_back(':');
    material.append(base::NumberToString(
        visit_time.ToDeltaSinceWindowsEpoch().InMicroseconds()));
    material.push_back(':');
    material.append(transition);
  }
  std::string hex =
      base::ToLowerASCII(base::HexEncode(crypto::SHA256HashString(material)));
  hex.resize(32);
  return base::Uuid::ParseLowercase(hex.substr(0, 8) + "-" + hex.substr(8, 4) +
                                    "-" + hex.substr(12, 4) + "-" +
                                    hex.substr(16, 4) + "-" + hex.substr(20));
}

template <typename Record>
std::vector<Record> RecordsOfType(std::vector<SyncRecord>& source) {
  std::vector<Record> result;
  result.reserve(source.size());
  for (SyncRecord& record : source) {
    if (Record* value = std::get_if<Record>(&record)) {
      result.push_back(std::move(*value));
    }
  }
  return result;
}

}  // namespace

ProfileSyncBackend::ProfileSyncBackend(
    base::FilePath database_path,
    base::Uuid device_id,
    base::Uuid session_id,
    std::string device_name,
    bool transport_enabled,
    int history_retention_days,
    bool bookmark_sync_enabled,
    SyncAuthorization profile_authorization,
    SettingAuthorizationSource setting_authorization,
    SyncNamespace sync_namespace)
    : database_path_(std::move(database_path)),
      device_id_(std::move(device_id)),
      session_id_(std::move(session_id)),
      device_name_(std::move(device_name)),
      profile_authorization_(std::move(profile_authorization)),
      setting_authorization_(std::move(setting_authorization)),
      sync_namespace_(std::move(sync_namespace)),
      transport_enabled_(transport_enabled),
      bookmark_sync_enabled_(bookmark_sync_enabled),
      history_retention_days_(
          IsValidHistoryRetentionDays(history_retention_days)
              ? history_retention_days
              : kDefaultHistoryRetentionDays),
      clock_(device_id_.AsLowercaseString()) {}

ProfileSyncBackend::~ProfileSyncBackend() {
  CloseSession();
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::Initialize() {
  local_store_issue_ = "store_unavailable";
  if (!ProfileScopeActive()) {
    return std::nullopt;
  }
  if (!base::CreateDirectory(database_path_.DirName())) {
    return std::nullopt;
  }
  store_ = std::make_unique<SyncStore>();
  if (!store_->Initialize(database_path_)) {
    if (store_->newer_schema()) {
      local_store_issue_ = "store_newer";
    } else if (store_->incompatible_schema()) {
      local_store_issue_ = "store_incompatible";
    }
    store_.reset();
    return std::nullopt;
  }
  shared_store_observation_.Observe(store_.get());

  // Restore the clock from every persisted data class, not merely the local
  // device row. This prevents a restart from issuing versions below a remote
  // future-skewed record that was already accepted.
  for (int raw = static_cast<int>(EntityType::kDevice);
       raw <= static_cast<int>(EntityType::kTabArchiveEntry); ++raw) {
    std::vector<SyncRecord> records;
    if (store_->GetRecords(static_cast<EntityType>(raw), &records) !=
        SyncStore::Result::kOk) {
      return std::nullopt;
    }
    for (const SyncRecord& record : records) {
      clock_.Observe(GetVersion(record).stamp);
    }
  }

  SyncRecord existing;
  const bool has_existing_device =
      store_->GetRecord(EntityType::kDevice, device_id_, &existing) ==
      SyncStore::Result::kOk;
  const base::Time now = base::Time::Now();
  std::vector<SyncRecord> old_sessions;
  if (store_->GetRecords(EntityType::kDeviceSession, &old_sessions) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  for (SyncRecord& value : old_sessions) {
    DeviceSessionRecord* session = std::get_if<DeviceSessionRecord>(&value);
    if (!session || session->device_id != device_id_ || !session->active) {
      continue;
    }
    session->active = false;
    session->last_seen = now;
    session->version = {.stamp = clock_.Tick(now)};
    if (!Put(*session)) {
      return std::nullopt;
    }
  }
  DeviceRecord device{
      .id = device_id_,
      .type = DeviceType::kMacDesktop,
      .display_name = device_name_.empty() ? "Mac" : device_name_,
      .created_at = now,
      .last_seen = now,
      .version = {.stamp = clock_.Tick(now)}};
  FitDeviceRecordForSync(&device);
  if (has_existing_device) {
    if (const DeviceRecord* old = std::get_if<DeviceRecord>(&existing)) {
      if (old->retired || old->tombstone) {
        return std::nullopt;  // A restart is not a new enrollment approval.
      }
      device.created_at = old->created_at;
    }
  }
  if (!Put(device)) {
    return std::nullopt;
  }
  if (!PublishLocalCapability()) {
    return std::nullopt;
  }

  session_record_ = {.id = session_id_,
                     .device_id = device_id_,
                     .started_at = now,
                     .last_seen = now,
                     .version = {.stamp = clock_.Tick(now)}};
  if (!Put(session_record_)) {
    return std::nullopt;
  }

  tabs_service_ = std::make_unique<DeviceTabsService>(store_.get(), device_id_);
  std::vector<RemoteTabRecord> stored_tabs;
  if (store_->GetRemoteTabs(&stored_tabs) != SyncStore::Result::kOk) {
    return std::nullopt;
  }
  for (RemoteTabRecord old : stored_tabs) {
    if (old.device_id != device_id_ || old.tombstone) {
      continue;
    }
    old.tombstone = true;
    old.version = {.stamp = clock_.Tick(now)};
    FitRemoteTabRecordForSync(&old);
    if (tabs_service_->RemoveLocalTab(old) != SyncStore::Result::kOk) {
      return std::nullopt;
    }
  }
  if (!EnforceRetention(now)) {
    return std::nullopt;
  }
  if (transport_enabled_) {
    InitializeProviderIfAvailable();
  }
  std::optional<SyncStateSnapshot> state = CurrentState();
  if (state) {
    local_store_issue_.clear();
  }
  return state;
}

std::optional<DeviceTabsSnapshot> ProfileSyncBackend::ReplaceLocalTabs(
    std::vector<LocalTabState> tabs) {
  // Source compatibility only: unqualified vectors have no completeness or
  // generation authority. There is deliberately no legacy/fallback writer.
  std::ignore = tabs;
  if (!tabs_service_) {
    return std::nullopt;
  }
  if (tabs_service_->Refresh() != SyncStore::Result::kOk) {
    return std::nullopt;
  }
  return tabs_service_->GetSnapshot();
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::MergeLocalTabTree(
    tab_tree::TabTreeSnapshot snapshot,
    bool initial_merge) {
  // Unqualified whole snapshots have neither a native field baseline nor the
  // original account/revision scope. The current path is receipt-backed
  // PrepareSharedTabProjection; no legacy writer remains behind this old seam.
  std::ignore = snapshot;
  std::ignore = initial_merge;
  return CurrentState();
}

std::optional<bool> ProfileSyncBackend::AddHistoryVisit(
    std::string url,
    std::string title,
    base::Time visit_time,
    std::string transition,
    int64_t visit_id) {
  if (!store_ || !ProfileScopeActive()) {
    return std::nullopt;  // Sync off or store not open: no clock tick.
  }
  const base::Uuid record_id =
      StableHistoryVisitId(device_id_, visit_id, url, visit_time, transition);
  HistoryRecord record{.id = record_id,
                       .device_id = device_id_,
                       .url = std::move(url),
                       .title = std::move(title),
                       .last_visit = visit_time,
                       .visit_count = 1,
                       .transition = std::move(transition),
                       .version = {.stamp = clock_.Tick(visit_time)}};
  if (!FitHistoryRecordForSync(&record)) {
    return false;  // Oversized URL stays in local history only.
  }
  return Put(record) ? std::make_optional(true) : std::nullopt;
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::TombstoneHistory(
    std::vector<std::string> urls,
    base::Time begin,
    base::Time end,
    bool all_history) {
  std::set<std::string> selected(urls.begin(), urls.end());
  std::vector<SyncRecord> records;
  if (!store_ || store_->GetRecords(EntityType::kHistoryEntry, &records) !=
                     SyncStore::Result::kOk) {
    return std::nullopt;
  }
  const base::Time now = base::Time::Now();
  for (SyncRecord& value : records) {
    HistoryRecord* record = std::get_if<HistoryRecord>(&value);
    if (!record || record->tombstone) {
      continue;
    }
    // A null bound leaves that side of the window open.
    const bool in_time = (begin.is_null() || record->last_visit >= begin) &&
                         (end.is_null() || record->last_visit < end);
    if (!all_history &&
        (!in_time || (!selected.empty() && !selected.contains(record->url)))) {
      continue;
    }
    record->tombstone = true;
    record->version = {.stamp = clock_.Tick(now)};
    // A row an older build authored may still carry a long title. Its address
    // cannot be cut, so such a tombstone is published unchanged.
    FitHistoryRecordForSync(record);
    if (!Put(*record)) {
      return std::nullopt;
    }
  }
  return CurrentState();
}

bool ProfileSyncBackend::HasLiveHistoryRecord(const std::string& url) {
  std::vector<SyncRecord> records;
  if (!store_ || store_->GetRecords(EntityType::kHistoryEntry, &records) !=
                     SyncStore::Result::kOk) {
    return true;  // Unknown is not "gone": the caller must keep the URL.
  }
  for (const SyncRecord& value : records) {
    const HistoryRecord* record = std::get_if<HistoryRecord>(&value);
    if (record && !record->tombstone && record->url == url) {
      return true;
    }
  }
  return false;
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::ApplyRemote(
    ProviderBatch batch) {
  if (!store_ || store_->ApplyRemoteBatch(batch) != SyncStore::Result::kOk) {
    return std::nullopt;
  }
  for (const SyncChange& change : batch.changes) {
    clock_.Observe(change.version.stamp);
  }
  return CurrentState();
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::Refresh() {
  return CurrentState();
}

std::vector<RemoteCommandRecord> ProfileSyncBackend::ClaimRemoteCommands(
    RemoteCommandPolicy policy,
    base::Time now) {
  std::vector<RemoteCommandRecord> claimed;
  std::vector<SyncRecord> records;
  if (!store_ || store_->GetRecords(EntityType::kRemoteCommand, &records) !=
                     SyncStore::Result::kOk) {
    return claimed;
  }
  for (SyncRecord& value : records) {
    RemoteCommandRecord* command = std::get_if<RemoteCommandRecord>(&value);
    if (!command || command->tombstone ||
        command->status != RemoteCommandStatus::kQueued ||
        command->target_device_id != device_id_) {
      continue;
    }
    RemoteCommandValidationFailure failure =
        ValidateRemoteCommandForExecution(*command, device_id_, policy, now);
    if (failure == RemoteCommandValidationFailure::kNone) {
      const SyncStore::Result replay = store_->ConsumeRemoteCommand(
          command->id, command->source_device_id, command->nonce_base64,
          command->expires_at, now);
      if (replay != SyncStore::Result::kOk) {
        failure = replay == SyncStore::Result::kAlreadyApplied
                      ? RemoteCommandValidationFailure::kInvalidPayload
                      : RemoteCommandValidationFailure::kInvalidPayload;
      }
    }
    if (failure != RemoteCommandValidationFailure::kNone) {
      command->status = RemoteCommandStatus::kFailed;
      command->result_code =
          failure == RemoteCommandValidationFailure::kInvalidPayload
              ? "replay_rejected"
              : SafeRemoteCommandFailureCode(failure);
      std::ignore = PutDomainRecordIfChanged(*command, now);
      continue;
    }
    command->status = RemoteCommandStatus::kDelivered;
    command->result_code.clear();
    if (PutDomainRecordIfChanged(*command, now)) {
      claimed.push_back(*command);
    }
  }
  return claimed;
}

bool ProfileSyncBackend::CompleteRemoteCommand(base::Uuid command_id,
                                               bool executed,
                                               std::string result_code) {
  SyncRecord value;
  if (!store_ || store_->GetRecord(EntityType::kRemoteCommand, command_id,
                                   &value) != SyncStore::Result::kOk) {
    return false;
  }
  RemoteCommandRecord* command = std::get_if<RemoteCommandRecord>(&value);
  if (!command || command->target_device_id != device_id_ ||
      command->status != RemoteCommandStatus::kDelivered) {
    return false;
  }
  command->status =
      executed ? RemoteCommandStatus::kExecuted : RemoteCommandStatus::kFailed;
  command->result_code = std::move(result_code);
  return PutDomainRecordIfChanged(*command, base::Time::Now());
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::SetTransportEnabled(
    bool enabled) {
  ResetBookmarkAuthorizationScope(enabled && bookmark_sync_enabled_);
  transport_enabled_ = enabled;
  if (!enabled) {
    pump_.reset();
    provider_.reset();
#if BUILDFLAG(IS_MAC)
    key_bootstrap_.reset();
    key_setup_waiters_.clear();
#endif
    key_setup_issue_.clear();
  } else {
    InitializeProviderIfAvailable();
  }
  return CurrentState();
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::SetHistoryRetentionDays(
    int days) {
  if (!IsValidHistoryRetentionDays(days)) {
    return std::nullopt;
  }
  history_retention_days_ = days;
  last_retention_run_ = base::Time();
  return EnforceRetention(base::Time::Now()) ? CurrentState() : std::nullopt;
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::UpsertAppearance(
    AppearanceRecord record) {
  return PutDomainRecordIfChanged(std::move(record), base::Time::Now())
             ? CurrentState()
             : std::nullopt;
}

std::optional<SyncStateSnapshot>
ProfileSyncBackend::ReplaceLocalExtensionInventory(
    std::vector<ExtensionInventoryRecord> records) {
  if (!store_) {
    return std::nullopt;
  }
  std::set<base::Uuid> live_ids;
  const base::Time now = base::Time::Now();
  for (ExtensionInventoryRecord& record : records) {
    if (record.device_id != device_id_ || record.tombstone ||
        !live_ids.insert(record.id).second ||
        !PutDomainRecordIfChanged(std::move(record), now)) {
      return std::nullopt;
    }
  }
  std::vector<SyncRecord> stored;
  if (store_->GetRecords(EntityType::kExtensionInventory, &stored) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  for (SyncRecord& value : stored) {
    ExtensionInventoryRecord* existing =
        std::get_if<ExtensionInventoryRecord>(&value);
    if (!existing || existing->device_id != device_id_ || existing->tombstone ||
        live_ids.contains(existing->id)) {
      continue;
    }
    existing->tombstone = true;
    if (!PutDomainRecordIfChanged(*existing, now)) {
      return std::nullopt;
    }
  }
  return CurrentState();
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::UpsertDeveloperAsset(
    DeveloperAssetRecord record) {
  return PutDomainRecordIfChanged(std::move(record), base::Time::Now())
             ? CurrentState()
             : std::nullopt;
}

void ProfileSyncBackend::SyncNow(
    base::OnceCallback<void(std::optional<SyncStateSnapshot>)> callback,
    bool user_initiated) {
  TouchSession();
#if BUILDFLAG(IS_MAC)
  // An offline start or a hung system service ended the setup for the whole
  // session. These read-only steps found nothing wrong, so they may repeat.
  if (!pump_ &&
      (key_setup_issue_ == "key_setup_fetch_failed" ||
       key_setup_issue_ == "key_setup_timed_out" ||
       key_setup_issue_ == "key_setup_busy" ||
       key_setup_issue_ == "key_setup_account_unavailable") &&
      (last_key_setup_retry_.is_null() ||
       base::TimeTicks::Now() - last_key_setup_retry_ >= base::Minutes(1))) {
    last_key_setup_retry_ = base::TimeTicks::Now();
    std::ignore = RetrySyncKeySetup();
  }
  if (!pump_ && key_bootstrap_) {
    key_bootstrap_->CheckWaitingKey();
    if (key_bootstrap_->pending()) {
      key_setup_waiters_.push_back(std::move(callback));
      return;
    }
  }
#endif
  if (!pump_) {
    std::move(callback).Run(CurrentState());
    return;
  }
  std::ignore = pump_->SyncNow(
      base::BindOnce(&ProfileSyncBackend::OnSyncFinished,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)),
      user_initiated);
}

void ProfileSyncBackend::SuspendWithoutPersisting() {
#if BUILDFLAG(IS_MAC)
  key_bootstrap_.reset();
  key_setup_waiters_.clear();
#endif
  RevokeSharedProjection();
  RevokeSharedCapture();
  ResetBookmarkAuthorizationScope(false);
  transport_enabled_ = false;
  weak_ptr_factory_.InvalidateWeakPtrs();
  pump_.reset();
  provider_.reset();

  // The next explicit enable starts a new backend and reconciles the previous
  // durable session then. Marking the in-memory session inactive here keeps
  // CloseSession() from writing session/tombstone mutations after opt-out.
  live_tabs_.clear();
  live_tab_windows_.clear();
  session_record_.active = false;
  tabs_service_.reset();
  shared_store_observation_.Reset();
  store_.reset();
}

void ProfileSyncBackend::CloseSession() {
#if BUILDFLAG(IS_MAC)
  key_bootstrap_.reset();
  key_setup_waiters_.clear();
#endif
  RevokeSharedProjection();
  RevokeSharedCapture();
  shared_store_observation_.Reset();
  // Service opt-out/shutdown revokes the original profile lease immediately.
  // Never bypass that lease through DeviceTabsService's low-level row helpers.
  // Session expiry is not deletion of the globally shared normal-tab tree.
  auto authority = CaptureSharedAuthorization(true);
  if (store_ && session_record_.active && authority && authority.Run()) {
    const base::Time now = base::Time::Now();
    std::vector<SyncRecord> changes;
    for (const auto& [key, live] : live_tabs_) {
      RemoteTabRecord closed = live;
      closed.tombstone = true;
      closed.version = {.stamp = clock_.Tick(now)};
      changes.emplace_back(std::move(closed));
    }
    auto ended = session_record_;
    ended.active = false;
    ended.last_seen = now;
    ended.version = {.stamp = clock_.Tick(now)};
    changes.emplace_back(std::move(ended));
    std::ignore = store_->PutLocalBatch(changes, authority);
  }
  if (store_) { std::ignore = store_->Checkpoint(); }
  ResetBookmarkAuthorizationScope(false);
  transport_enabled_ = false;
  weak_ptr_factory_.InvalidateWeakPtrs();
  pump_.reset();
  provider_.reset();
  live_tabs_.clear();
  live_tab_windows_.clear();
  session_record_.active = false;
}

bool ProfileSyncBackend::EnforceRetention(base::Time now) {
  if (!store_) {
    return false;
  }
  if (!last_retention_run_.is_null() &&
      now - last_retention_run_ < base::Days(1)) {
    return true;
  }
  if (history_retention_days_ >= 0) {
    std::vector<SyncRecord> history;
    if (store_->GetRecords(EntityType::kHistoryEntry, &history) !=
        SyncStore::Result::kOk) {
      return false;
    }
    const base::Time cutoff = now - base::Days(history_retention_days_);
    for (SyncRecord& value : history) {
      HistoryRecord* record = std::get_if<HistoryRecord>(&value);
      if (!record || record->tombstone || record->last_visit >= cutoff) {
        continue;
      }
      record->tombstone = true;
      record->version = {.stamp = clock_.Tick(now)};
      if (!Put(*record)) {
        return false;
      }
    }
  }
  if (store_->CompactExpiredTombstones(now, kTombstoneRetention) != SyncStore::Result::kOk ||
      store_->PruneMaintenanceData() != SyncStore::Result::kOk) {
    return false;
  }
  last_retention_run_ = now;
  return true;
}

template <typename Record>
bool ProfileSyncBackend::Put(const Record& record) {
  // The store is absent while sync is off or failed to open; history and
  // tab observers still report (29 Sep 2026: a crash on a history visit
  // during the real Arc import).
  if (!store_ || !ProfileScopeActive()) {
    return false;
  }
  const SyncStore::Result result = store_->PutLocalRecord(record);
  return result == SyncStore::Result::kOk ||
         result == SyncStore::Result::kAlreadyApplied;
}

template <typename Record>
bool ProfileSyncBackend::PutDomainRecordIfChanged(Record record,
                                                  base::Time mutation_time) {
  if (!store_) {
    return false;
  }
  SyncRecord existing;
  const SyncStore::Result found = store_->GetRecord(
      GetEntityType(SyncRecord(record)), record.id, &existing);
  if (found == SyncStore::Result::kOk) {
    const Record* old = std::get_if<Record>(&existing);
    if (!old) {
      return false;
    }
    record.version = old->version;
    record.field_versions = old->field_versions;
    if (record == *old) {
      return true;
    }
  } else if (found != SyncStore::Result::kNotFound) {
    return false;
  }
  record.version = {.stamp = clock_.Tick(mutation_time)};
  return Put(record);
}

void ProfileSyncBackend::TouchSession() {
  if (!store_ || !session_record_.active) {
    return;
  }
  const base::Time now = base::Time::Now();
  if (now - session_record_.last_seen < kSessionHeartbeatInterval) {
    return;
  }
  session_record_.last_seen = now;
  session_record_.version = {.stamp = clock_.Tick(now)};
  std::ignore = Put(session_record_);
}

std::optional<SyncStateSnapshot> ProfileSyncBackend::CurrentState() {
  if (!store_ || !EnforceRetention(base::Time::Now())) {
    return std::nullopt;
  }
  if (!tabs_service_ || tabs_service_->Refresh() != SyncStore::Result::kOk) {
    return std::nullopt;
  }
  SyncStateSnapshot state{
      .transport = {.enabled = transport_enabled_,
                    .provider_available = provider_ != nullptr,
                    .account_transition_pending =
                        key_setup_issue_ == "key_setup_account_changed" ||
                        (provider_ && provider_->IsAccountTransitionPending()),
                    .zone_recovery_pending =
                        provider_ && provider_->IsZoneRecoveryPending(),
                    .bookmark_consent_revoked =
                        provider_ && provider_->IsBookmarkConsentRevoked(),
                    .pending_outbox =
                        base::saturated_cast<int>(store_->PendingOutboxCount()),
                    .retry = store_->GetRetryState(),
                    .key_setup_issue =
                        provider_ && !provider_->GetKeySetupIssue().empty()
                            ? provider_->GetKeySetupIssue()
                            : key_setup_issue_},
      .device_tabs = tabs_service_->GetSnapshot()};
  std::vector<SyncRecord> records;
  if (store_->GetRecords(EntityType::kWorkspace, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.workspaces = RecordsOfType<WorkspaceRecord>(records);
  if (store_->GetRecords(EntityType::kTreeNode, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.tree_nodes = RecordsOfType<TreeNodeRecord>(records);
  if (store_->GetRecords(EntityType::kHistoryEntry, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.history = RecordsOfType<HistoryRecord>(records);
  if (store_->GetRecords(EntityType::kAppearance, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.appearance = RecordsOfType<AppearanceRecord>(records);
  if (store_->GetRecords(EntityType::kPermittedSetting, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.permitted_settings = RecordsOfType<PermittedSettingRecord>(records);
  if (store_->GetRecords(EntityType::kExtensionInventory, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.extension_inventory = RecordsOfType<ExtensionInventoryRecord>(records);
  if (store_->GetRecords(EntityType::kDeveloperAsset, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.developer_assets = RecordsOfType<DeveloperAssetRecord>(records);
  if (store_->GetRecords(EntityType::kBookmark, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  if (bookmark_sync_enabled_) {
    state.bookmarks = RecordsOfType<BookmarkRecord>(records);
  }
  if (store_->GetRecords(EntityType::kDeviceCapability, &records) !=
      SyncStore::Result::kOk) {
    return std::nullopt;
  }
  state.device_capabilities = RecordsOfType<DeviceCapabilityRecord>(records);
  state.shared_tabs = SharedTabState();
  state.structure_revision = store_->structure_revision();
  return state;
}

void ProfileSyncBackend::OnSyncFinished(
    base::OnceCallback<void(std::optional<SyncStateSnapshot>)> callback,
    bool success,
    std::string safe_error) {
  std::ignore = success;
  std::ignore = safe_error;
  std::move(callback).Run(CurrentState());
}

}  // namespace ahoi::sync
