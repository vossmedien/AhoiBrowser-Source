// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac_internal.h"

namespace ahoi::sync {

bool CloudKitSyncProviderMac::Core::Initialize() {
  if (!cryptor_ || !owner_runner_ || !profile_authorization_ ||
      !profile_authorization_.Run()) {
    return false;
  }
  NSString* container_id = ToNSString(configuration_.container_identifier);
  CKContainer* container = [CKContainer containerWithIdentifier:container_id];
  if (!container) {
    return false;
  }
  CKDatabase* database = container.privateCloudDatabase;
  database_ = database;
  zone_id_ = [[CKRecordZoneID alloc]
      initWithZoneName:ToNSString(configuration_.zone_name)
             ownerName:CKCurrentUserDefaultName];
  delegate_core_ =
      [[AhoiCloudKitSyncDelegate alloc] initWithCore:weak_from_this()];
  CKSyncEngineStateSerialization* state;
  {
    base::AutoLock guard(lock_);
    LoadInbox();
    state = LoadState();
    if (persisted_state_invalid_) {
      return false;  // Preserve incompatible/corrupt bytes; no silent reset.
    }
    HydrateDeferredBookmarks();
    HydrateDeferredSettings();
  }
  CKSyncEngineConfiguration* engine_configuration =
      [[CKSyncEngineConfiguration alloc] initWithDatabase:database
                                       stateSerialization:state
                                                 delegate:delegate_core_];
  engine_configuration.automaticallySync = configuration_.automatically_sync;
  if (!configuration_.subscription_identifier.empty()) {
    engine_configuration.subscriptionID =
        ToNSString(configuration_.subscription_identifier);
  }
  engine_ = [[CKSyncEngine alloc] initWithConfiguration:engine_configuration];
  if (!account_transition_pending_ && !zone_recovery_pending_) {
    CKRecordZone* zone = [[CKRecordZone alloc] initWithZoneID:zone_id_];
    [engine_.state
        addPendingDatabaseChanges:@[ [[CKSyncEnginePendingZoneSave alloc]
                                      initWithZone:zone] ]];
    if (subscription_rebound_)
      SaveConfiguredSubscription(database);
  }
  if (engine_) {
    StartZoneFetchBaseline();
  }
  return engine_ != nil;
}

void CloudKitSyncProviderMac::Core::HandleEvent(CKSyncEngineEvent* event) {
  base::AutoLock guard(lock_);
  if (shutting_down_ || !profile_authorization_ ||
      !profile_authorization_.Run()) {
    return;
  }
  switch (event.type) {
    case CKSyncEngineEventTypeStateUpdate:
      PersistState(event.stateUpdateEvent.stateSerialization);
      break;
    case CKSyncEngineEventTypeAccountChange:
      HandleAccountChange(event.accountChangeEvent.changeType,
                          event.accountChangeEvent.previousUser,
                          event.accountChangeEvent.currentUser);
      break;
    case CKSyncEngineEventTypeFetchedDatabaseChanges:
      for (CKSyncEngineFetchedZoneDeletion* deletion in event
               .fetchedDatabaseChangesEvent.deletions) {
        if ([deletion.zoneID isEqual:zone_id_]) {
          zone_recovery_pending_ = true;
          zone_fetch_token_ = nil;
          ClearDeferredSettings();
          PersistInbox();
        }
      }
      break;
    case CKSyncEngineEventTypeFetchedRecordZoneChanges:
      if (account_transition_pending_ || zone_recovery_pending_) {
        break;
      }
      for (CKSyncEngineFetchedRecordDeletion* deletion in event
               .fetchedRecordZoneChangesEvent.deletions) {
        ReceiveFetchedDeletion(deletion.recordID, deletion.recordType);
      }
      for (CKRecord* record in event.fetchedRecordZoneChangesEvent
               .modifications) {
        ReceiveFetchedRecord(record);
      }
      if (PersistInbox() && !download_callback_ &&
          event.fetchedRecordZoneChangesEvent.modifications.count) {
        ScheduleIncomingNotification();
      }
      // Physical record deletions are not translated into domain deletion;
      // only authenticated tombstones are accepted.
      break;
    case CKSyncEngineEventTypeSentRecordZoneChanges:
      HandleSent(event.sentRecordZoneChangesEvent);
      break;
    case CKSyncEngineEventTypeSentDatabaseChanges:
      if (upload_callback_ &&
          (event.sentDatabaseChangesEvent.failedZoneSaves.count ||
           event.sentDatabaseChangesEvent.failedZoneDeletes.count)) {
        ++upload_unresolved_count_;
        upload_error_ = "provider_error";
        upload_failure_stage_ = "zone_failure";
      }
      break;
    case CKSyncEngineEventTypeDidFetchRecordZoneChanges:
      if (event.didFetchRecordZoneChangesEvent.error) {
        NSError* error = event.didFetchRecordZoneChangesEvent.error;
        download_error_ = SafeCloudKitError(error);
        if (error.code == CKErrorZoneNotFound ||
            error.code == CKErrorUserDeletedZone) {
          zone_recovery_pending_ = true;
          PersistInbox();
        }
      }
      break;
    default:
      break;
  }
}

CKSyncEngineRecordZoneChangeBatch* CloudKitSyncProviderMac::Core::NextBatch(
    CKSyncEngine* engine,
    CKSyncEngineSendChangesContext* context) {
  uint64_t generation;
  NSMutableArray* changes = [NSMutableArray array];
  {
    base::AutoLock guard(lock_);
    if (!TransportAllowed() || shutting_down_ ||
        account_transition_pending_ || zone_recovery_pending_ ||
        operations_cancelling_) {
      return nil;
    }
    generation = transport_generation_;
    for (CKSyncEnginePendingRecordZoneChange* change in engine.state
             .pendingRecordZoneChanges) {
      const auto record =
          pending_records_.find(ToString(change.recordID.recordName));
      if (record != pending_records_.end() &&
          (!IsBookmarkRecord(record->second) || BookmarkAllowed()) &&
          PendingSettingAllowed(record->second) &&
          [context.options.scope containsRecordID:change.recordID] &&
          change.type == CKSyncEnginePendingRecordZoneChangeTypeSaveRecord) {
        [changes addObject:change];
      }
    }
  }
  if (changes.count == 0) {
    return nil;
  }
  std::weak_ptr<Core> weak_core = weak_from_this();
  return [[CKSyncEngineRecordZoneChangeBatch alloc]
      initWithPendingChanges:changes
              recordProvider:^CKRecord*(CKRecordID* record_id) {
                std::shared_ptr<Core> core = weak_core.lock();
                if (!core) {
                  return nil;
                }
                return core->PendingRecordForGeneration(
                    ToString(record_id.recordName), generation);
              }];
}

}  // namespace ahoi::sync
#pragma clang diagnostic pop
