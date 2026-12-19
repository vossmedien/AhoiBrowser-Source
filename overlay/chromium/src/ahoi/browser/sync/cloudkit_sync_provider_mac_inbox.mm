// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac_internal.h"

namespace ahoi::sync {

void CloudKitSyncProviderMac::Core::ReceiveFetchedRecord(CKRecord* record) {
  lock_.AssertAcquired();
  if (!TransportAllowed() ||
      (zone_id_ && ![record.recordID.zoneID isEqual:zone_id_])) {
    return;
  }
  if (IsCloudKitKeyBootstrapRecord(record)) {
    if (!MatchesCloudKitKeyBootstrapRecord(
            record, zone_id_, configuration_.key_version,
            configuration_.verified_key_sha256)) {
      key_setup_issue_ = "key_setup_claim_changed";
      ++transport_generation_;
      RequestOperationCancellation();
    }
    return;  // Authenticated control metadata is never a domain/quarantine row.
  }
  if (IsBookmarkRecord(record)) {
    const std::string key = ToString(record.recordID.recordName);
    const auto previous = materialized_bookmark_keys_.find(key);
    if (previous != materialized_bookmark_keys_.end()) {
      fetched_changes_.erase(previous->second);
      materialized_bookmark_keys_.erase(previous);
    }
    opaque_bookmark_records_[key] = [record copy];
    bookmark_quarantine_ids_.erase(key);
    HydrateDeferredBookmarks();
    return;
  }
  if (EntityTypeForDataClass(record[@"dataClass"]) ==
      EntityType::kPermittedSetting) {
    // EncodeCloudKitSyncRecord binds the record name and entity ID to the same
    // UUID; keeping this copy encrypted is therefore keyed by the setting.
    const std::string key = ToString(record.recordID.recordName);
    const auto previous = materialized_setting_keys_.find(key);
    if (previous != materialized_setting_keys_.end()) {
      fetched_changes_.erase(previous->second);
      materialized_setting_keys_.erase(previous);
    }
    extension_setup_materialized_ids_.erase(base::Uuid::ParseLowercase(key));
    opaque_setting_records_[key] = [record copy];
    HydrateDeferredSettings();
    return;
  }
  auto change = Decode(record);
  if (!change) {
    change = MakeCloudKitQuarantineMarker(
        EntityTypeForDataClass(record[@"dataClass"])
            .value_or(EntityType::kDevice));
  }
  fetched_changes_[change->entity_id.AsLowercaseString()] = std::move(*change);
}

void CloudKitSyncProviderMac::Core::ReceiveFetchedDeletion(
    CKRecordID* record_id,
    NSString* record_type) {
  lock_.AssertAcquired();
  if ([record_id.zoneID isEqual:zone_id_] &&
      ([record_id.recordName isEqual:@"payload-key-bootstrap-v1"] ||
       [record_type isEqual:@"AhoiKeyBootstrapClaim"])) {
    key_setup_issue_ = "key_setup_claim_changed";
    ++transport_generation_;
    RequestOperationCancellation();
  }
  if ([record_id.zoneID isEqual:zone_id_]) {
    const std::string key = ToString(record_id.recordName);
    opaque_setting_records_.erase(key);
    extension_setup_materialized_ids_.erase(base::Uuid::ParseLowercase(key));
    const auto materialized = materialized_setting_keys_.find(key);
    if (materialized != materialized_setting_keys_.end()) {
      fetched_changes_.erase(materialized->second);
      materialized_setting_keys_.erase(materialized);
    }
  }
}

void CloudKitSyncProviderMac::Core::MaterializeBookmarkRecord(
    const std::string& key,
    CKRecord* record) {
  lock_.AssertAcquired();
  if (!BookmarkAllowed() || materialized_bookmark_keys_.contains(key)) {
    return;
  }
  auto change = Decode(record);
  if (!change) {
    change = MakeCloudKitQuarantineMarker(EntityType::kBookmark);
    const auto stored =
        bookmark_quarantine_ids_.try_emplace(key, change->entity_id).first;
    change->entity_id = stored->second;
    change->mutation_id = "cloud-invalid:" + stored->second.AsLowercaseString();
  }
  const std::string materialized_key = change->entity_id.AsLowercaseString();
  materialized_bookmark_keys_[key] = materialized_key;
  fetched_changes_[materialized_key] = std::move(*change);
}

void CloudKitSyncProviderMac::Core::HydrateDeferredBookmarks() {
  lock_.AssertAcquired();
  if (!BookmarkAllowed()) {
    return;
  }
  for (const auto& [key, record] : opaque_bookmark_records_) {
    MaterializeBookmarkRecord(key, record);
  }
}

void CloudKitSyncProviderMac::Core::MaterializeSettingRecord(
    const std::string& key,
    CKRecord* record) {
  lock_.AssertAcquired();
  const base::Uuid setting_id = base::Uuid::ParseLowercase(key);
  if (!setting_id.is_valid() || materialized_setting_keys_.contains(key)) {
    return;
  }
  const auto authorization = GetSettingAuthorizationLocked(setting_id);
  if (authorization && authorization.Run()) {
    auto change = Decode(record);
    if (!change) {
      change = MakeCloudKitQuarantineMarker(EntityType::kPermittedSetting);
    }
    const std::string entity_id = change->entity_id.AsLowercaseString();
    fetched_changes_[entity_id] = std::move(*change);
    materialized_setting_keys_[key] = entity_id;
    return;
  }
  const auto extension_setup_authorization =
      setting_authorization_
          ? setting_authorization_.Run(ExtensionSetupCategoryConsentId())
          : SyncAuthorization();
  if (!extension_setup_authorization || !extension_setup_authorization.Run()) {
    return;
  }
  auto change = Decode(record);
  SyncRecord decoded;
  if (!change || change->entity_type != EntityType::kPermittedSetting ||
      change->entity_id != setting_id ||
      !ValidateChangeEnvelope(*change, &decoded)) {
    return;
  }
  const auto& setting = std::get<PermittedSettingRecord>(decoded);
  if (!DecodeExtensionSetupSetting(setting).has_value()) {
    return;
  }
  extension_setup_materialized_ids_.insert(setting_id);
  const std::string entity_id = change->entity_id.AsLowercaseString();
  fetched_changes_[entity_id] = std::move(*change);
  materialized_setting_keys_[key] = entity_id;
}

void CloudKitSyncProviderMac::Core::HydrateDeferredSettings() {
  lock_.AssertAcquired();
  for (const auto& [key, record] : opaque_setting_records_) {
    MaterializeSettingRecord(key, record);
  }
}

void CloudKitSyncProviderMac::Core::ClearDeferredSettings() {
  lock_.AssertAcquired();
  for (const auto& entry : materialized_setting_keys_) {
    fetched_changes_.erase(entry.second);
  }
  opaque_setting_records_.clear();
  materialized_setting_keys_.clear();
  extension_setup_materialized_ids_.clear();
}

}  // namespace ahoi::sync
#pragma clang diagnostic pop
