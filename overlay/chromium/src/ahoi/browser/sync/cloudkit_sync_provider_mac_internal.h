// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_CLOUDKIT_SYNC_PROVIDER_MAC_INTERNAL_H_
#define AHOI_BROWSER_SYNC_CLOUDKIT_SYNC_PROVIDER_MAC_INTERNAL_H_

#import <CloudKit/CloudKit.h>
#import <Foundation/Foundation.h>

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_key_bootstrap_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_quarantine.h"
#include "ahoi/browser/sync/cloudkit_sync_record_codec_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_util_mac.h"
#include "ahoi/browser/sync/extension_setup_setting.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_payload_cryptor.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/synchronization/lock.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"

API_AVAILABLE(macos(14.0))
@interface AhoiCloudKitSyncDelegate : NSObject <CKSyncEngineDelegate>
- (instancetype)initWithCore:
    (std::weak_ptr<ahoi::sync::CloudKitSyncProviderMac::Core>)core;
- (void)invalidate;
- (std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core>)lockCore;
- (void)completeUpload:(NSError*)error generation:(uint64_t)generation;
- (void)fetchZoneChanges:(NSError*)engineError generation:(uint64_t)generation;
@end
namespace ahoi::sync {
class CloudKitSyncProviderMac::Core
    : public std::enable_shared_from_this<CloudKitSyncProviderMac::Core> {
 public:
  Core(const CloudKitSyncConfigurationMac& configuration,
       base::FilePath state_path,
       std::unique_ptr<SyncPayloadCryptor> cryptor,
       bool bookmark_sync_enabled,
       SyncAuthorization profile_authorization,
       SettingAuthorizationSource setting_authorization = {});
  ~Core();
  void SetBookmarkSyncEnabled(bool enabled);
  void CancelPendingOperations();
  // Starts a new transport generation without leaving a caller unanswered.
  void RevokePendingCallsLocked();
  SyncAuthorization GetSettingAuthorization(const base::Uuid& id) {
    base::AutoLock guard(lock_);
    return GetSettingAuthorizationLocked(id);
  }
  void ReceiveRecordForTesting(CKRecord* record);
  base::RepeatingCallback<bool()> MakeDelayedRecordDeliveryForTesting(
      CKRecord* record);
  void ReadCachedChangesForTesting(std::string token,
                                   DownloadCallback callback);
  void AccountChangedForTesting();
  void AccountSignedInForTesting(CKRecordID* current_user);
  void HandleAccountChange(CKSyncEngineAccountChangeType type,
                           CKRecordID* previous_user,
                           CKRecordID* current_user) API_AVAILABLE(macos(14.0));
  void LoadInboxForTesting();

  void Shutdown() {
    __strong CKSyncEngine* engine = nil;
    __strong AhoiCloudKitSyncDelegate* delegate = nil;
    {
      base::AutoLock guard(lock_);
      if (shutting_down_) {
        return;
      }
      shutting_down_ = true;
      engine = engine_;
      delegate = delegate_core_;
      engine_ = nil;
      delegate_core_ = nil;
      upload_callback_.Reset();
      download_callback_.Reset();
      incoming_callback_.Reset();
      ++incoming_notification_id_;
    }

    // Invalidation stops new delegate entries. A callback that already locked
    // the weak Core is serialized by |lock_| and observes |shutting_down_|, so
    // it cannot persist transport state after this method returns.
    [delegate invalidate];
    [engine cancelOperationsWithCompletionHandler:^{
    }];
  }
  bool Initialize() API_AVAILABLE(macos(14.0));
  void Upload(std::vector<SyncChange> changes, UploadCallback callback);
  void Download(std::string change_token, DownloadCallback callback);
  bool SendBeforeExit(const SyncChange& change, base::TimeDelta timeout);
  void SetIncomingCallback(IncomingCallback callback);
  void ReadPendingChanges(std::string change_token,
                          SyncAuthorization authorization,
                          DownloadCallback callback);
  bool AcknowledgeDownloaded(const std::string& change_token,
                             SyncAuthorization authorization);
  void ScheduleIncomingNotification();
  SyncAuthorization BindReadAuthorization(
      uint64_t generation,
      std::vector<SyncAuthorization> settings);
  SyncAuthorization GetDownloadAuthorization(const std::string& token);
  bool DownloadSettingsAuthorized() const;
  void CompleteUpload(NSError* error, uint64_t generation);
  void CompleteDownload(NSError* error, uint64_t generation);
  // CKSyncEngine reads the database's change list only after a push or on
  // app activation; an explicit fetchChanges logs "no zone IDs needing to be
  // fetched". A manual pass therefore reads this zone itself, with its own
  // server change token, after the engine's fetch. Records take the engine's
  // receive path; a failure here never fails the engine's result.
  void FetchZoneChanges(NSError* engine_error, uint64_t generation);
  void HandleEvent(CKSyncEngineEvent* event) API_AVAILABLE(macos(14.0));
  CKSyncEngineRecordZoneChangeBatch* NextBatch(
      CKSyncEngine* engine,
      CKSyncEngineSendChangesContext* context) API_AVAILABLE(macos(14.0));
  bool IsAccountTransitionPending() {
    base::AutoLock guard(lock_);
    return !shutting_down_ && account_transition_pending_;
  }
  CKSyncEngineFetchChangesOptions* FetchOptions(
      CKSyncEngineFetchChangesContext* context) API_AVAILABLE(macos(14.0)) {
    base::AutoLock guard(lock_);
    CKSyncEngineFetchChangesOptions* options = [context.options copy];
    options.scope = [[CKSyncEngineFetchChangesScope alloc]
        initWithZoneIDs:zone_id_ && TransportAllowed()
                            ? [NSSet setWithObject:zone_id_]
                            : [NSSet set]];
    return options;
  }
  std::string GetKeySetupIssue() {
    base::AutoLock guard(lock_);
    return key_setup_issue_;
  }
  bool IsBookmarkConsentRevoked() {
    base::AutoLock guard(lock_);
    return bookmark_consent_revoked_;
  }
  BookmarkSyncAuthorization GetBookmarkSyncAuthorization();
  SyncAuthorization GetTransportAuthorization();
  bool IsZoneRecoveryPending() {
    base::AutoLock guard(lock_);
    return !shutting_down_ && zone_recovery_pending_;
  }
  bool ConfirmRecovery(bool account_transition, bool allow_local_upload) {
    base::AutoLock guard(lock_);
    if (shutting_down_ || !engine_ || operations_cancelling_) {
      return false;
    }
    bool& pending = account_transition ? account_transition_pending_
                                       : zone_recovery_pending_;
    if (!pending) {
      return false;
    }
    if (account_transition && base::PathExists(state_path_) &&
        !base::DeleteFile(state_path_)) {
      return false;
    }
    [engine_.state
        removePendingRecordZoneChanges:engine_.state.pendingRecordZoneChanges];
    pending_records_.clear();
    pending_setting_authorizations_.clear();
    server_records_.clear();
    saved_change_tags_.clear();
    ClearDeferredSettings();
    pending_mutations_.clear();
    upload_acknowledgements_.clear();
    zone_fetch_token_ = nil;
    zone_fetch_refetch_ = false;
    pending = false;
    if (!PersistInbox()) {
      pending = true;
      return false;
    }
    if (account_transition_pending_ || zone_recovery_pending_) {
      return true;
    }
    CKRecordZone* zone = [[CKRecordZone alloc] initWithZoneID:zone_id_];
    [engine_.state
        addPendingDatabaseChanges:@[ [[CKSyncEnginePendingZoneSave alloc]
                                      initWithZone:zone] ]];
    (void)allow_local_upload;
    return true;
  }

  bool PersistInboxForTesting() {
    base::AutoLock guard(lock_);
    return !shutting_down_ && PersistInbox();
  }

 private:
  SyncAuthorization GetSettingAuthorizationLocked(const base::Uuid& id) const {
    lock_.AssertAcquired();
    if (!setting_authorization_) {
      return {};
    }
    auto scope = setting_authorization_.Run(id);
    if (scope && scope.Run()) {
      return scope;
    }
    if (extension_setup_materialized_ids_.contains(id)) {
      return setting_authorization_.Run(ExtensionSetupCategoryConsentId());
    }
    return {};
  }
  bool PendingSettingAllowed(CKRecord* record) const {
    lock_.AssertAcquired();
    if (EntityTypeForDataClass(record[@"dataClass"]) !=
        EntityType::kPermittedSetting) {
      return true;
    }
    const auto found = pending_setting_authorizations_.find(
        ToString(record.recordID.recordName));
    return found != pending_setting_authorizations_.end() && found->second &&
           found->second.Run();
  }
  static bool IsBookmarkRecord(CKRecord* record) {
    return EntityTypeForDataClass(record[@"dataClass"]) ==
           EntityType::kBookmark;
  }
  static bool SameUploadedPayload(CKRecord* left, CKRecord* right) {
    NSData* left_payload = left.encryptedValues[@"encryptedValue"];
    NSData* right_payload = right.encryptedValues[@"encryptedValue"];
    return [left.recordID isEqual:right.recordID] &&
           [left_payload isKindOfClass:[NSData class]] &&
           [right_payload isKindOfClass:[NSData class]] &&
           [left_payload isEqualToData:right_payload];
  }
  static bool DomainCovers(const SyncRecord& covering,
                           const SyncRecord& original) {
    // Use the domain's complete field clocks, immutable identities, terminal
    // command states and absorbing archive deletion. The envelope topclock or
    // position in an outbox page alone proves none of these properties.
    SyncRecord merged;
    const auto decision = MergeRecordFields(original, covering, &merged);
    return decision == MergeDecision::kAcceptIncoming ||
           decision == MergeDecision::kDuplicate;
  }
  bool UploadKeyAuthorized(const std::string& key) const;
  bool StageUploadMergeInput(const std::string& key,
                             const SyncChange& change,
                             CKRecord* encrypted_source = nil);
  bool AcknowledgeCoveredMutations(const std::string& key,
                                   const SyncRecord& stored);
  bool TransportAllowed() const {
    lock_.AssertAcquired();
    return profile_authorization_ && profile_authorization_.Run() &&
           !shutting_down_ && !persisted_state_invalid_ &&
           key_setup_issue_.empty() &&
           (configuration_.verified_key_sha256.empty() ||
            (configuration_.verified_key_authorization &&
             configuration_.verified_key_authorization.Run())) &&
           !account_transition_pending_ && !zone_recovery_pending_;
  }
  bool BookmarkAllowed() const {
    lock_.AssertAcquired();
    return TransportAllowed() && bookmark_sync_enabled_ &&
           !account_transition_pending_ && !zone_recovery_pending_ &&
           !bookmark_consent_revoked_;
  }
  std::optional<SyncChange> Decode(CKRecord* record) {
    lock_.AssertAcquired();
    if (!TransportAllowed() || !cryptor_ ||
        (IsBookmarkRecord(record) && !BookmarkAllowed())) {
      return std::nullopt;
    }
    return DecodeCloudKitSyncRecord(record, *cryptor_);
  }

  void HandleSent(CKSyncEngineSentRecordZoneChangesEvent* event)
      API_AVAILABLE(macos(14.0)) {
    lock_.AssertAcquired();
    if (!TransportAllowed() || account_transition_pending_ ||
        zone_recovery_pending_ || operations_cancelling_) {
      return;
    }
    for (CKRecord* record in event.savedRecords) {
      if ((IsBookmarkRecord(record) && !BookmarkAllowed()) ||
          !PendingSettingAllowed(record)) {
        continue;
      }
      const std::string key = ToString(record.recordID.recordName);
      const auto attempted = pending_records_.find(key);
      if (attempted == pending_records_.end() ||
          !SameUploadedPayload(record, attempted->second)) {
        // A cancelled older operation must not acknowledge a newer mutation
        // that reused this record ID after category approval changed.
        continue;
      }
      server_records_[key] = record;
      saved_change_tags_[key] = record.recordChangeTag;
      const auto saved = Decode(record);
      SyncRecord stored;
      if (saved && ValidateChangeEnvelope(*saved, &stored) &&
          AcknowledgeCoveredMutations(key, stored)) {
        ++upload_saved_count_;
      } else {
        ++upload_unresolved_count_;
        upload_error_ = "provider_error";
        upload_failure_stage_ = "uncovered_mutation";
        continue;
      }
      pending_records_.erase(key);
      pending_setting_authorizations_.erase(key);
      if (EntityTypeForDataClass(record[@"dataClass"]) ==
          EntityType::kPermittedSetting) {
        opaque_setting_records_.erase(key);
        materialized_setting_keys_.erase(key);
        extension_setup_materialized_ids_.erase(
            base::Uuid::ParseLowercase(key));
      }
    }
    for (CKSyncEngineFailedRecordSave* failure in event.failedRecordSaves) {
      NSError* error = failure.error;
      ++upload_failed_count_;
      upload_item_error_code_ = error.code;
      upload_item_error_is_cloudkit_ =
          [error.domain isEqualToString:CKErrorDomain];
      CKRecord* server = error.userInfo[CKRecordChangedErrorServerRecordKey];
      const std::string key = ToString(failure.record.recordID.recordName);
      if ((IsBookmarkRecord(failure.record) && !BookmarkAllowed()) ||
          !PendingSettingAllowed(failure.record)) {
        ++upload_unresolved_count_;
        upload_failure_stage_ = "item_lease_revoked";
        if (server && IsBookmarkRecord(server)) {
          ReceiveFetchedRecord(server);
          PersistInbox();
        }
        continue;
      }
      const auto attempted = pending_records_.find(key);
      if (attempted == pending_records_.end() ||
          !SameUploadedPayload(failure.record, attempted->second)) {
        ++upload_unresolved_count_;
        upload_failure_stage_ = "unmatched_item";
        continue;
      }
      if (upload_item_error_is_cloudkit_ &&
          error.code == CKErrorServerRecordChanged && server &&
          [server.recordID isEqual:failure.record.recordID]) {
        server_records_[key] = server;
        std::optional<SyncChange> remote = Decode(server);
        std::optional<SyncChange> local = Decode(failure.record);
        SyncRecord remote_record, local_record;
        const bool valid = remote && local &&
                           ValidateChangeEnvelope(*remote, &remote_record) &&
                           ValidateChangeEnvelope(*local, &local_record);
        // Even an incomparable server result must reach the durable domain
        // merge. Never ACK it merely because its envelope clock is newer.
        if (valid && !StageUploadMergeInput(key, *remote, server)) {
          ++upload_unresolved_count_;
          upload_error_ = "provider_error";
          upload_failure_stage_ = "persist_newer_remote";
          continue;
        }
        if (valid && DomainCovers(remote_record, local_record)) {
          if (AcknowledgeCoveredMutations(key, remote_record)) {
            ++upload_resolved_count_;
          } else {
            ++upload_unresolved_count_;
            upload_failure_stage_ = "unmatched_mutation";
            continue;
          }
          pending_records_.erase(key);
          pending_setting_authorizations_.erase(key);
          // CloudKit did not save this conflict, but the validated server
          // version already satisfies the mutation. Do not leave a phantom
          // save in the engine after acknowledging its outbox entry.
          [engine_.state removePendingRecordZoneChanges:@[
            [[CKSyncEnginePendingRecordZoneChange alloc]
                initWithRecordID:failure.record.recordID
                            type:
                                CKSyncEnginePendingRecordZoneChangeTypeSaveRecord]
          ]];
          continue;
        }
        if (valid) {
          NoteMergeRequired();
          continue;
        }
      }
      ++upload_unresolved_count_;
      upload_failure_stage_ = "item_failure";
      upload_error_ = SafeCloudKitError(error);
      if (error.code == CKErrorZoneNotFound ||
          error.code == CKErrorUserDeletedZone) {
        zone_recovery_pending_ = true;
        PersistInbox();
      }
    }
    if (event.failedRecordDeletes.count) {
      upload_unresolved_count_ += event.failedRecordDeletes.count;
      upload_error_ = "provider_error";
      upload_failure_stage_ = "unexpected_record_delete";
    }
  }

  // The newer server version (or the queued original) is staged for the
  // domain merge. "merge_required" lets the pump import it and resend at
  // once; it never masks another failure category of the same send.
  void NoteMergeRequired() {
    ++upload_unresolved_count_;
    if (upload_error_.empty() || upload_error_ == "merge_required")
      upload_error_ = "merge_required";
    upload_failure_stage_ = "domain_merge_required";
  }

  void LogUploadOutcome(const std::string& stage, NSError* error) const {
    // Numeric codes stay observable when Foundation redacts dynamic strings.
    int stage_code = 0;
    if (stage == "ok")
      stage_code = 1;
    else if (stage == "resolved_partial")
      stage_code = 2;
    else if (stage == "item_lease_revoked")
      stage_code = 3;
    else if (stage == "unmatched_item")
      stage_code = 4;
    else if (stage == "persist_newer_remote")
      stage_code = 5;
    else if (stage == "unmatched_mutation")
      stage_code = 6;
    else if (stage == "item_failure")
      stage_code = 7;
    else if (stage == "unexpected_record_delete")
      stage_code = 8;
    else if (stage == "zone_failure")
      stage_code = 9;
    else if (stage == "lease_revoked")
      stage_code = 10;
    else if (stage == "empty_ack")
      stage_code = 11;
    else if (stage == "send_completion")
      stage_code = 12;
    else if (stage == "cached_covered")
      stage_code = 13;
    else if (stage == "domain_merge_required")
      stage_code = 14;
    else if (stage == "uncovered_mutation")
      stage_code = 15;
    NSString* domain = !error ? @"none"
                       : [error.domain isEqualToString:CKErrorDomain]
                           ? @"CKErrorDomain"
                           : @"other";
    NSLog(@"AhoiSyncUpload stageCode=%d stage=%@ domain=%@ code=%ld "
           "itemDomain=%@ itemCode=%ld expected=%zu "
           "saved=%zu resolved=%zu cached=%zu unresolved=%zu ack=%zu",
          stage_code, ToNSString(stage), domain, static_cast<long>(error.code),
          upload_item_error_is_cloudkit_ ? @"CKErrorDomain" : @"other",
          static_cast<long>(upload_item_error_code_),
          upload_expected_mutations_.size(), upload_saved_count_,
          upload_resolved_count_, upload_cached_count_,
          upload_unresolved_count_, upload_acknowledgements_.size());
  }

  CKSyncEngineStateSerialization* LoadState() API_AVAILABLE(macos(14.0));
  NSData* BindConfiguredSubscription(NSData* data);
  void SaveConfiguredSubscription(CKDatabase* database);
  void PersistState(CKSyncEngineStateSerialization* state)
      API_AVAILABLE(macos(14.0));
  bool AcknowledgeLastDelivery(const std::string& change_token);
  void LoadInbox();
  bool PersistInbox();
  void LoadCachedChange(NSDictionary* item);
  void ReceiveFetchedRecord(CKRecord* record);
  void ReceiveFetchedDeletion(CKRecordID* record_id, NSString* record_type);
  void StartZoneFetchBaseline();
  void RunZoneFetch(uint64_t generation, bool baseline, bool for_download)
      API_AVAILABLE(macos(14.0));
  bool ZoneFetchCurrent(uint64_t generation) const;
  void FinishZoneFetch(NSError* error,
                       uint64_t generation,
                       bool baseline,
                       bool for_download);
  void MaterializeBookmarkRecord(const std::string& key, CKRecord* record);
  void HydrateDeferredBookmarks();
  void MaterializeSettingRecord(const std::string& key, CKRecord* record);
  void HydrateDeferredSettings();
  void ClearDeferredSettings();
  void ResetAccountState();
  void RequestOperationCancellation();
  CKRecord* PendingRecordForGeneration(const std::string& key,
                                       uint64_t generation);
  void DispatchUpload(UploadCallback callback,
                      uint64_t generation,
                      bool success,
                      std::vector<std::string> acknowledged,
                      std::string error);
  void DispatchDownload(DownloadCallback callback,
                        uint64_t generation,
                        bool success,
                        ProviderBatch batch,
                        std::string error);

  const CloudKitSyncConfigurationMac configuration_;
  const base::FilePath state_path_;
  const base::FilePath inbox_path_;
  std::unique_ptr<SyncPayloadCryptor> cryptor_;
  const SyncAuthorization profile_authorization_;
  const SettingAuthorizationSource setting_authorization_;
  scoped_refptr<base::SequencedTaskRunner> owner_runner_;
  __strong AhoiCloudKitSyncDelegate* delegate_core_ = nil;
  __strong CKSyncEngine* engine_ = nil;
  __strong CKRecordZoneID* zone_id_ = nil;
  __strong CKDatabase* database_ = nil;
  // Server change token of the manual zone fetch, persisted in the inbox. It
  // is independent of the engine's own (opaque) zone token.
  __strong CKServerChangeToken* zone_fetch_token_ = nil;
  // The server expired |zone_fetch_token_|: the next manual read is a full
  // one, not a metadata-only baseline.
  bool zone_fetch_refetch_ = false;
  // Change tags of this client's own saves (HandleSent only), to skip their
  // echo in the manual zone fetch.
  std::map<std::string, __strong NSString*> saved_change_tags_;
  std::map<std::string, __strong CKRecord*> pending_records_;
  std::map<std::string, SyncAuthorization> pending_setting_authorizations_;
  std::map<std::string, __strong CKRecord*> server_records_;
  // Every original ID, envelope version and field-clock payload survives
  // coalescing. A SavedRecord can acknowledge only the originals it covers.
  std::map<std::string, std::vector<SyncChange>> pending_mutations_;
  std::map<std::string, SyncChange> fetched_changes_;
  // Keep native encrypted records until their decoded delivery is acknowledged.
  // The persisted cache never grants permission to decrypt them after restart.
  std::map<std::string, __strong CKRecord*> opaque_bookmark_records_;
  // Settings without local consent remain encrypted until a later authorized
  // provider initialization can materialize them.
  std::map<std::string, __strong CKRecord*> opaque_setting_records_;
  std::map<std::string, std::string> materialized_setting_keys_;
  std::set<base::Uuid> extension_setup_materialized_ids_;
  std::map<std::string, std::string> materialized_bookmark_keys_;
  std::map<std::string, base::Uuid> bookmark_quarantine_ids_;
  std::set<std::string> upload_acknowledgements_;
  // Includes every original input, not just one ID per physical CKRecord.
  std::set<std::string> upload_expected_mutations_;
  std::map<std::string, SyncAuthorization> upload_setting_authorizations_;
  size_t upload_saved_count_ = 0;
  size_t upload_failed_count_ = 0;
  size_t upload_resolved_count_ = 0;
  size_t upload_cached_count_ = 0;
  size_t upload_unresolved_count_ = 0;
  NSInteger upload_item_error_code_ = 0;
  bool upload_item_error_is_cloudkit_ = false;
  std::string upload_failure_stage_;
  UploadCallback upload_callback_;
  DownloadCallback download_callback_;
  IncomingCallback incoming_callback_;
  SyncAuthorization download_authorization_;
  std::string download_authorization_token_;
  std::vector<SyncAuthorization> download_setting_authorizations_;
  bool incoming_notification_pending_ = false;
  uint64_t incoming_notification_id_ = 0;
  std::string upload_error_;
  std::string download_error_;
  std::string download_base_token_;
  std::string last_delivery_token_;
  std::map<std::string, std::string> last_delivery_mutations_;
  uint64_t download_generation_ = 0;
  uint64_t transport_generation_ = 0;
  uint64_t upload_generation_ = 0;
  bool bookmark_sync_enabled_ = false;
  bool bookmark_consent_revoked_ = false;
  bool operations_cancelling_ = false;
  bool inbox_persistence_failed_ = false;
  bool persisted_state_invalid_ = false;
  // The loaded engine state remembered another database subscription and
  // now names the configured one (see cloudkit_sync_subscription_mac.h).
  bool subscription_rebound_ = false;
  bool account_transition_pending_ = false;
  bool zone_recovery_pending_ = false;
  bool shutting_down_ = false;
  std::string key_setup_issue_;
  base::Lock lock_;
};

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_CLOUDKIT_SYNC_PROVIDER_MAC_INTERNAL_H_
