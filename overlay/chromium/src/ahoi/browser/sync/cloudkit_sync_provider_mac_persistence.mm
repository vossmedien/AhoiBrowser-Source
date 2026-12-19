// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac_internal.h"
#include "ahoi/browser/sync/cloudkit_sync_subscription_mac.h"

namespace ahoi::sync {
namespace {

std::optional<SyncChange> DecodeCachedChange(NSDictionary* item) {
  NSString* mutation_id = item[@"mutationID"];
  NSString* entity_id = item[@"entityID"];
  NSString* device = item[@"device"];
  NSString* payload = item[@"payload"];
  NSNumber* entity_type = item[@"entityType"];
  NSNumber* kind = item[@"kind"];
  NSNumber* model = item[@"model"];
  NSNumber* physical = item[@"physical"];
  NSNumber* logical = item[@"logical"];
  if (![mutation_id isKindOfClass:[NSString class]] ||
      ![entity_id isKindOfClass:[NSString class]] ||
      ![device isKindOfClass:[NSString class]] ||
      ![payload isKindOfClass:[NSString class]] ||
      ![entity_type isKindOfClass:[NSNumber class]] ||
      ![kind isKindOfClass:[NSNumber class]] ||
      ![model isKindOfClass:[NSNumber class]] ||
      ![physical isKindOfClass:[NSNumber class]] ||
      ![logical isKindOfClass:[NSNumber class]]) {
    return std::nullopt;
  }
  const int raw_type = entity_type.intValue;
  const int raw_kind = kind.intValue;
  if (raw_type < static_cast<int>(EntityType::kDevice) ||
      raw_type > static_cast<int>(EntityType::kTabArchiveEntry) ||
      raw_kind < static_cast<int>(ChangeKind::kUpsert) ||
      raw_kind > static_cast<int>(ChangeKind::kDelete)) {
    return std::nullopt;
  }
  SyncChange change{
      .mutation_id = ToString(mutation_id),
      .entity_type = static_cast<EntityType>(raw_type),
      .entity_id = base::Uuid::ParseLowercase(ToString(entity_id)),
      .kind = static_cast<ChangeKind>(raw_kind),
      .version = {.model_version = model.intValue,
                  .stamp = {.physical_time_us = physical.longLongValue,
                            .logical = logical.unsignedIntValue,
                            .device_tiebreak = ToString(device)}},
      .payload = ToString(payload)};
  SyncRecord decoded;
  if (!ValidateChangeEnvelope(change, &decoded) &&
      !IsCloudKitQuarantineMarker(change)) {
    return std::nullopt;
  }
  return change;
}

}  // namespace

CKSyncEngineStateSerialization* CloudKitSyncProviderMac::Core::LoadState() {
  if (persisted_state_invalid_) {
    return nil;
  }
  NSData* data =
      [NSData dataWithContentsOfFile:ToNSString(state_path_.value())];
  if (!data) {
    return nil;
  }
  data = BindConfiguredSubscription(data);
  NSError* error = nil;
  CKSyncEngineStateSerialization* state = [NSKeyedUnarchiver
      unarchivedObjectOfClass:[CKSyncEngineStateSerialization class]
                     fromData:data
                        error:&error];
  if (!state || error) {
    account_transition_pending_ = zone_recovery_pending_ = true;
    bookmark_sync_enabled_ = false;
    bookmark_consent_revoked_ = true;
    persisted_state_invalid_ = true;
    return nil;
  }
  return state;
}

NSData* CloudKitSyncProviderMac::Core::BindConfiguredSubscription(
    NSData* data) {
  const std::string& configured = configuration_.subscription_identifier;
  const std::optional<EngineSubscriptionState> remembered =
      ReadEngineSubscription(data);
  if (!remembered ||
      !ShouldRebindEngineSubscription(*remembered, configured)) {
    return data;
  }
  // CKSyncEngine never revisits the subscription it adopted. Point it at the
  // configured one and let it save that. The old subscription may belong to
  // another client or test in the same database: it is not deleted.
  NSData* rebound = RebindEngineSubscription(data, configured);
  NSLog(@"AhoiSyncSubscription action=%@",
        rebound ? @"rebind" : @"rebind_unrecognized_state");
  if (!rebound) {
    return data;
  }
  subscription_rebound_ = true;
  return rebound;
}

void CloudKitSyncProviderMac::Core::SaveConfiguredSubscription(
    CKDatabase* database) {
  // Create-only and idempotent: the engine also saves it (needsToSave), but
  // pushes must not depend on that private behavior alone.
  CKDatabaseSubscription* subscription = [[CKDatabaseSubscription alloc]
      initWithSubscriptionID:ToNSString(
                                 configuration_.subscription_identifier)];
  CKNotificationInfo* info = [[CKNotificationInfo alloc] init];
  info.shouldSendContentAvailable = YES;
  subscription.notificationInfo = info;
  CKModifySubscriptionsOperation* operation =
      [[CKModifySubscriptionsOperation alloc]
          initWithSubscriptionsToSave:@[ subscription ]
              subscriptionIDsToDelete:@[]];
  operation.qualityOfService = NSQualityOfServiceUtility;
  operation.modifySubscriptionsCompletionBlock =
      ^(NSArray<CKSubscription*>*, NSArray<CKSubscriptionID>*,
        NSError* error) {
        NSLog(@"AhoiSyncSubscription action=save ok=%d code=%ld",
              error == nil, static_cast<long>(error.code));
      };
  [database addOperation:operation];
}

void CloudKitSyncProviderMac::Core::PersistState(
    CKSyncEngineStateSerialization* state) {
  // A failed opaque cache write must not advance the engine checkpoint past
  // ciphertext that has not reached disk. Restart can refetch from the old one.
  if (!key_setup_issue_.empty() || persisted_state_invalid_ ||
      account_transition_pending_ || zone_recovery_pending_ ||
      (inbox_persistence_failed_ && !PersistInbox())) {
    return;
  }
  NSError* error = nil;
  NSData* data = [NSKeyedArchiver archivedDataWithRootObject:state
                                       requiringSecureCoding:YES
                                                       error:&error];
  if (!data || error) {
    return;
  }
  base::CreateDirectory(state_path_.DirName());
  [data writeToFile:ToNSString(state_path_.value())
            options:NSDataWritingAtomic
              error:nil];
}

bool CloudKitSyncProviderMac::Core::AcknowledgeLastDelivery(
    const std::string& change_token) {
  if (last_delivery_token_.empty())
    return true;
  if (change_token.empty() || change_token != last_delivery_token_) {
    return false;
  }
  auto previous_changes = fetched_changes_;
  auto previous_opaque = opaque_bookmark_records_;
  auto previous_opaque_settings = opaque_setting_records_;
  auto previous_materialized = materialized_bookmark_keys_;
  auto previous_materialized_settings = materialized_setting_keys_;
  auto previous_extension_setup_ids = extension_setup_materialized_ids_;
  auto previous_quarantine = bookmark_quarantine_ids_;
  auto previous_mutations = last_delivery_mutations_;
  auto previous_token = last_delivery_token_;
  for (const auto& [id, mutation_id] : last_delivery_mutations_) {
    auto current = fetched_changes_.find(id);
    if (current == fetched_changes_.end() ||
        current->second.mutation_id != mutation_id) {
      continue;
    }
    for (auto it = materialized_bookmark_keys_.begin();
         it != materialized_bookmark_keys_.end();) {
      if (it->second == id) {
        opaque_bookmark_records_.erase(it->first);
        bookmark_quarantine_ids_.erase(it->first);
        it = materialized_bookmark_keys_.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = materialized_setting_keys_.begin();
         it != materialized_setting_keys_.end();) {
      if (it->second == id) {
        opaque_setting_records_.erase(it->first);
        extension_setup_materialized_ids_.erase(
            base::Uuid::ParseLowercase(it->first));
        it = materialized_setting_keys_.erase(it);
      } else {
        ++it;
      }
    }
    fetched_changes_.erase(current);
  }
  last_delivery_mutations_.clear();
  last_delivery_token_.clear();
  if (DownloadSettingsAuthorized() && PersistInbox())
    return true;
  fetched_changes_ = std::move(previous_changes);
  opaque_bookmark_records_ = std::move(previous_opaque);
  opaque_setting_records_ = std::move(previous_opaque_settings);
  materialized_bookmark_keys_ = std::move(previous_materialized);
  materialized_setting_keys_ = std::move(previous_materialized_settings);
  extension_setup_materialized_ids_ = std::move(previous_extension_setup_ids);
  bookmark_quarantine_ids_ = std::move(previous_quarantine);
  last_delivery_mutations_ = std::move(previous_mutations);
  last_delivery_token_ = std::move(previous_token);
  return false;
}

void CloudKitSyncProviderMac::Core::LoadCachedChange(NSDictionary* item) {
  NSNumber* type = item[@"entityType"];
  if ([type isKindOfClass:[NSNumber class]] &&
      type.intValue == static_cast<int>(EntityType::kBookmark)) {
    // Current caches retain bookmarks exclusively as encrypted CKRecords.
    // A decoded-cache entry is incompatible, never an implicit consent grant.
    persisted_state_invalid_ = true;
    return;
  }
  if (auto change = DecodeCachedChange(item)) {
    if (change->entity_type == EntityType::kPermittedSetting) {
      const auto authorization =
          GetSettingAuthorizationLocked(change->entity_id);
      if (!authorization || !authorization.Run()) {
        // An older inbox may still contain plaintext from before the opaque
        // setting cache. Do not restore it after consent was withdrawn.
        return;
      }
    }
    fetched_changes_[change->entity_id.AsLowercaseString()] =
        std::move(*change);
  } else {
    persisted_state_invalid_ = true;
  }
}

void CloudKitSyncProviderMac::Core::LoadInbox() {
  NSData* data =
      [NSData dataWithContentsOfFile:ToNSString(inbox_path_.value())];
  if (!data) {
    return;
  }
  NSError* error = nil;
  id root = [NSJSONSerialization JSONObjectWithData:data
                                            options:0
                                              error:&error];
  if (error || ![root isKindOfClass:[NSDictionary class]]) {
    account_transition_pending_ = zone_recovery_pending_ = true;
    bookmark_sync_enabled_ = false;
    bookmark_consent_revoked_ = true;
    persisted_state_invalid_ = true;
    return;
  }
  NSDictionary* dictionary = root;
  NSNumber* format = dictionary[@"syncFormatVersion"];
  if (![format isKindOfClass:[NSNumber class]] ||
      ![format isEqualToNumber:@(kCurrentModelVersion)] ||
      dictionary[@"legacyBookmarks"]) {
    account_transition_pending_ = zone_recovery_pending_ = true;
    bookmark_sync_enabled_ = false;
    bookmark_consent_revoked_ = true;
    persisted_state_invalid_ = true;
    return;
  }
  NSNumber* generation = dictionary[@"generation"];
  if ([generation isKindOfClass:[NSNumber class]]) {
    download_generation_ = generation.unsignedLongLongValue;
  }
  account_transition_pending_ =
      [dictionary[@"accountTransitionPending"] boolValue];
  zone_recovery_pending_ = [dictionary[@"zoneRecoveryPending"] boolValue];
  bookmark_consent_revoked_ = account_transition_pending_ ||
                              [dictionary[@"bookmarkConsentRevoked"] boolValue];
  if (bookmark_consent_revoked_) {
    bookmark_sync_enabled_ = false;
  }
  NSString* zone_token = dictionary[@"zoneFetchToken"];
  if ([zone_token isKindOfClass:[NSString class]]) {
    // Optional: an unreadable token only means the next manual pass
    // re-establishes one; it never invalidates the inbox.
    NSData* archive = [[NSData alloc] initWithBase64EncodedString:zone_token
                                                          options:0];
    zone_fetch_token_ =
        archive ? [NSKeyedUnarchiver
                      unarchivedObjectOfClass:[CKServerChangeToken class]
                                     fromData:archive
                                        error:nil]
                : nil;
  }
  NSNumber* zone_refetch = dictionary[@"zoneFetchRefetch"];
  if ([zone_refetch isKindOfClass:[NSNumber class]]) {
    zone_fetch_refetch_ = zone_refetch.boolValue;
  }
  NSString* delivery_token = dictionary[@"lastDeliveryToken"];
  if ([delivery_token isKindOfClass:[NSString class]]) {
    last_delivery_token_ = ToString(delivery_token);
  }
  NSDictionary* delivered_mutations = dictionary[@"deliveredMutations"];
  if ([delivered_mutations isKindOfClass:[NSDictionary class]]) {
    for (id key in delivered_mutations) {
      id mutation = delivered_mutations[key];
      if ([key isKindOfClass:[NSString class]] &&
          [mutation isKindOfClass:[NSString class]]) {
        last_delivery_mutations_[ToString(key)] = ToString(mutation);
      }
    }
  }
  NSArray* changes = dictionary[@"changes"];
  if (![changes isKindOfClass:[NSArray class]]) {
    persisted_state_invalid_ = true;
    return;
  }
  for (id value in changes) {
    if (![value isKindOfClass:[NSDictionary class]]) {
      persisted_state_invalid_ = true;
      return;
    }
    LoadCachedChange(value);
  }
  if (account_transition_pending_) {
    return;
  }
  NSArray* opaque = dictionary[@"opaqueBookmarks"];
  if (![opaque isKindOfClass:[NSArray class]]) {
    persisted_state_invalid_ = true;
    return;
  }
  for (id value in opaque) {
    if (![value isKindOfClass:[NSString class]]) {
      account_transition_pending_ = zone_recovery_pending_ = true;
      break;
    }
    NSData* archive = [[NSData alloc] initWithBase64EncodedString:value
                                                          options:0];
    NSError* archive_error = nil;
    CKRecord* record =
        archive ? [NSKeyedUnarchiver unarchivedObjectOfClass:[CKRecord class]
                                                    fromData:archive
                                                       error:&archive_error]
                : nil;
    if (!record || archive_error || !IsBookmarkRecord(record)) {
      account_transition_pending_ = zone_recovery_pending_ = true;
      break;
    }
    const std::string key = ToString(record.recordID.recordName);
    opaque_bookmark_records_[key] = record;
  }
  id opaque_settings_value = dictionary[@"opaqueSettings"];
  NSArray* opaque_settings = opaque_settings_value ?: @[];
  if (![opaque_settings isKindOfClass:[NSArray class]]) {
    persisted_state_invalid_ = true;
    return;
  }
  for (id value in opaque_settings) {
    if (![value isKindOfClass:[NSString class]]) {
      persisted_state_invalid_ = true;
      return;
    }
    NSData* archive = [[NSData alloc] initWithBase64EncodedString:value
                                                          options:0];
    NSError* archive_error = nil;
    CKRecord* record =
        archive ? [NSKeyedUnarchiver unarchivedObjectOfClass:[CKRecord class]
                                                    fromData:archive
                                                       error:&archive_error]
                : nil;
    if (!record || archive_error ||
        EntityTypeForDataClass(record[@"dataClass"]) !=
            EntityType::kPermittedSetting) {
      persisted_state_invalid_ = true;
      return;
    }
    ReceiveFetchedRecord(record);
  }
  NSDictionary* quarantined = dictionary[@"bookmarkQuarantineIDs"];
  if ([quarantined isKindOfClass:[NSDictionary class]]) {
    for (id key in quarantined) {
      id value = quarantined[key];
      if (![key isKindOfClass:[NSString class]] ||
          ![value isKindOfClass:[NSString class]]) {
        continue;
      }
      const base::Uuid marker = base::Uuid::ParseLowercase(ToString(value));
      if (marker.is_valid() &&
          opaque_bookmark_records_.contains(ToString(key))) {
        bookmark_quarantine_ids_[ToString(key)] = marker;
      }
    }
  }
  if (account_transition_pending_) {
    bookmark_sync_enabled_ = false;
    bookmark_consent_revoked_ = true;
    persisted_state_invalid_ = true;
  }
}

bool CloudKitSyncProviderMac::Core::PersistInbox() {
  if (persisted_state_invalid_) {
    return false;
  }
  NSMutableArray* changes = [NSMutableArray array];
  for (const auto& [id, change] : fetched_changes_) {
    if (change.entity_type == EntityType::kBookmark) {
      continue;
    }
    if (change.entity_type == EntityType::kPermittedSetting) {
      const auto authorization =
          GetSettingAuthorizationLocked(change.entity_id);
      if (!authorization || !authorization.Run()) {
        continue;
      }
    }
    [changes addObject:@{
      @"mutationID" : ToNSString(change.mutation_id),
      @"entityType" : @(static_cast<int>(change.entity_type)),
      @"entityID" : ToNSString(change.entity_id.AsLowercaseString()),
      @"kind" : @(static_cast<int>(change.kind)),
      @"model" : @(change.version.model_version),
      @"physical" : @(change.version.stamp.physical_time_us),
      @"logical" : @(change.version.stamp.logical),
      @"device" : ToNSString(change.version.stamp.device_tiebreak),
      @"payload" : ToNSString(change.payload),
    }];
  }
  NSMutableArray* opaque = [NSMutableArray array];
  for (const auto& [id, record] : opaque_bookmark_records_) {
    NSError* archive_error = nil;
    NSData* data = [NSKeyedArchiver archivedDataWithRootObject:record
                                         requiringSecureCoding:YES
                                                         error:&archive_error];
    if (!data || archive_error) {
      inbox_persistence_failed_ = true;
      return false;
    }
    [opaque addObject:[data base64EncodedStringWithOptions:0]];
  }
  NSMutableArray* opaque_settings = [NSMutableArray array];
  if (account_transition_pending_) {
    opaque_setting_records_.clear();
  }
  for (const auto& [id, record] : opaque_setting_records_) {
    NSError* archive_error = nil;
    NSData* data = [NSKeyedArchiver archivedDataWithRootObject:record
                                         requiringSecureCoding:YES
                                                         error:&archive_error];
    if (!data || archive_error) {
      inbox_persistence_failed_ = true;
      return false;
    }
    [opaque_settings addObject:[data base64EncodedStringWithOptions:0]];
  }
  NSMutableDictionary* delivered_mutations = [NSMutableDictionary dictionary];
  for (const auto& [id, mutation] : last_delivery_mutations_) {
    delivered_mutations[ToNSString(id)] = ToNSString(mutation);
  }
  NSMutableDictionary* quarantined = [NSMutableDictionary dictionary];
  for (const auto& [key, marker] : bookmark_quarantine_ids_) {
    quarantined[ToNSString(key)] = ToNSString(marker.AsLowercaseString());
  }
  NSString* zone_token = @"";
  if (zone_fetch_token_) {
    NSData* archive =
        [NSKeyedArchiver archivedDataWithRootObject:zone_fetch_token_
                              requiringSecureCoding:YES
                                              error:nil];
    zone_token = archive ? [archive base64EncodedStringWithOptions:0] : @"";
  }
  NSDictionary* root = @{
    @"syncFormatVersion" : @(kCurrentModelVersion),
    @"zoneFetchToken" : zone_token,
    @"zoneFetchRefetch" : @(zone_fetch_refetch_),
    @"generation" : @(download_generation_),
    @"accountTransitionPending" : @(account_transition_pending_),
    @"zoneRecoveryPending" : @(zone_recovery_pending_),
    // This is a revocation marker, never a persisted approval.
    @"bookmarkConsentRevoked" : @(bookmark_consent_revoked_),
    @"lastDeliveryToken" : ToNSString(last_delivery_token_),
    @"deliveredMutations" : delivered_mutations,
    @"changes" : changes,
    @"opaqueBookmarks" : opaque,
    @"opaqueSettings" : opaque_settings,
    @"bookmarkQuarantineIDs" : quarantined,
  };
  NSError* error = nil;
  NSData* data = [NSJSONSerialization dataWithJSONObject:root
                                                 options:0
                                                   error:&error];
  inbox_persistence_failed_ = !data || error ||
                              !base::CreateDirectory(inbox_path_.DirName()) ||
                              ![data writeToFile:ToNSString(inbox_path_.value())
                                         options:NSDataWritingAtomic
                                           error:nil];
  return !inbox_persistence_failed_;
}

}  // namespace ahoi::sync
#pragma clang diagnostic pop
