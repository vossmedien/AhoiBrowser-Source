// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ahoi/browser/sync/cloudkit_sync_provider_mac.h"

#import <CloudKit/CloudKit.h>
#import <Foundation/Foundation.h>

#include <map>
#include <set>
#include <utility>

#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_quarantine.h"
#include "ahoi/browser/sync/cloudkit_sync_record_codec_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_util_mac.h"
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
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac_internal.h"

@implementation AhoiCloudKitSyncDelegate {
  base::Lock _lock;
  std::weak_ptr<ahoi::sync::CloudKitSyncProviderMac::Core> _core;
}
- (instancetype)initWithCore:
    (std::weak_ptr<ahoi::sync::CloudKitSyncProviderMac::Core>)core {
  if ((self = [super init])) {
    _core = std::move(core);
  }
  return self;
}
- (void)invalidate {
  base::AutoLock guard(_lock);
  _core.reset();
}
- (std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core>)lockCore {
  base::AutoLock guard(_lock);
  return _core.lock();
}
- (void)completeUpload:(NSError*)error generation:(uint64_t)generation {
  if (std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core> core =
          [self lockCore]) {
    core->CompleteUpload(error, generation);
  }
}
- (void)fetchZoneChanges:(NSError*)engineError generation:(uint64_t)generation {
  if (std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core> core =
          [self lockCore]) {
    core->FetchZoneChanges(engineError, generation);
  }
}
- (void)syncEngine:(CKSyncEngine*)syncEngine
       handleEvent:(CKSyncEngineEvent*)event {
  if (std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core> core =
          [self lockCore]) {
    core->HandleEvent(event);
  }
}
- (CKSyncEngineRecordZoneChangeBatch*)syncEngine:(CKSyncEngine*)syncEngine
             nextRecordZoneChangeBatchForContext:
                 (CKSyncEngineSendChangesContext*)context {
  std::shared_ptr<ahoi::sync::CloudKitSyncProviderMac::Core> core =
      [self lockCore];
  return core ? core->NextBatch(syncEngine, context) : nil;
}
- (CKSyncEngineFetchChangesOptions*)syncEngine:(CKSyncEngine*)syncEngine
             nextFetchChangesOptionsForContext:
                 (CKSyncEngineFetchChangesContext*)context {
  if (auto core = [self lockCore]) {
    return core->FetchOptions(context);
  }
  return [[CKSyncEngineFetchChangesOptions alloc]
      initWithScope:[[CKSyncEngineFetchChangesScope alloc]
                        initWithZoneIDs:[NSSet set]]];
}
@end

namespace ahoi::sync {

CloudKitSyncProviderMac::Core::Core(
    const CloudKitSyncConfigurationMac& configuration,
    base::FilePath state_path,
    std::unique_ptr<SyncPayloadCryptor> cryptor,
    bool bookmark_sync_enabled,
    SyncAuthorization profile_authorization,
    SettingAuthorizationSource setting_authorization)
    : configuration_(configuration),
      state_path_(std::move(state_path)),
      inbox_path_(state_path_.AddExtensionASCII("inbox")),
      cryptor_(std::move(cryptor)),
      profile_authorization_(std::move(profile_authorization)),
      setting_authorization_(std::move(setting_authorization)),
      owner_runner_(base::SequencedTaskRunner::GetCurrentDefault()),
      bookmark_sync_enabled_(bookmark_sync_enabled) {}

CloudKitSyncProviderMac::Core::~Core() {
  Shutdown();
}

bool CloudKitSyncProviderMac::Core::ZoneFetchCurrent(
    uint64_t generation) const {
  lock_.AssertAcquired();
  return !shutting_down_ && database_ && zone_id_ &&
         generation == transport_generation_ && TransportAllowed() &&
         !operations_cancelling_;
}

void CloudKitSyncProviderMac::Core::StartZoneFetchBaseline() {
  uint64_t generation;
  bool baseline;
  {
    base::AutoLock guard(lock_);
    if (zone_fetch_token_ || !ZoneFetchCurrent(transport_generation_)) {
      return;
    }
    generation = transport_generation_;
    // A persisted expired-token recovery must start with record delivery, not
    // the metadata-only first-contact fetch.
    baseline = !zone_fetch_refetch_;
  }
  if (@available(macOS 14.0, *)) {
    RunZoneFetch(generation, baseline, /*for_download=*/false);
  }
}

void CloudKitSyncProviderMac::Core::FetchZoneChanges(NSError* engine_error,
                                                     uint64_t generation) {
  bool run = false;
  bool baseline = false;
  {
    base::AutoLock guard(lock_);
    run = !engine_error && download_callback_ && ZoneFetchCurrent(generation);
    baseline = !zone_fetch_token_ && !zone_fetch_refetch_;
  }
  if (!run) {
    CompleteDownload(engine_error, generation);
    return;
  }
  if (@available(macOS 14.0, *)) {
    RunZoneFetch(generation, baseline, /*for_download=*/true);
  } else {
    CompleteDownload(nil, generation);
  }
}

// Without any token yet, the first read only establishes one: metadata-only
// pages (no ciphertext, no records delivered). The engine's launch fetch
// already covered the zone; a later pass then reads only what changed since.
// A token the server expired is replaced by a full read (nil token, every
// field), so changes made meanwhile are not skipped.
void CloudKitSyncProviderMac::Core::RunZoneFetch(uint64_t generation,
                                                 bool baseline,
                                                 bool for_download) {
  CKDatabase* database;
  CKRecordZoneID* zone;
  CKFetchRecordZoneChangesConfiguration* zone_configuration =
      [[CKFetchRecordZoneChangesConfiguration alloc] init];
  {
    base::AutoLock guard(lock_);
    database = database_;
    zone = zone_id_;
    zone_configuration.previousServerChangeToken =
        baseline ? nil : zone_fetch_token_;
  }
  if (baseline) {
    zone_configuration.desiredKeys = @[];
  }
  CKFetchRecordZoneChangesOperation* operation =
      [[CKFetchRecordZoneChangesOperation alloc]
                 initWithRecordZoneIDs:@[ zone ]
          configurationsByRecordZoneID:@{zone : zone_configuration}];
  operation.fetchAllChanges = YES;
  operation.qualityOfService = for_download ? NSQualityOfServiceUserInitiated
                                            : NSQualityOfServiceUtility;
  std::weak_ptr<Core> weak = weak_from_this();
  // A record delivered with an error must be read again: the token does not
  // advance past it in this operation.
  auto record_failed = std::make_shared<bool>(false);
  // An idle poll reports the known token. Rewriting the whole inbox for it,
  // several times every few seconds, is pure disk load.
  auto received = std::make_shared<bool>(false);
  auto throttled = std::make_shared<NSError* __strong>(nil);
  if (!baseline) {
    operation.recordWasChangedBlock =
        ^(CKRecordID* record_id, CKRecord* record, NSError* error) {
          if (!record || error) {
            *record_failed = true;
            return;
          }
          const auto core = weak.lock();
          if (!core) {
            return;
          }
          base::AutoLock guard(core->lock_);
          if (!core->ZoneFetchCurrent(generation)) {
            // Fenced for a moment, for example by an account re-check: this
            // record was not taken, so the token must not pass it.
            *record_failed = true;
            return;
          }
          // This client's own save comes back unchanged: the change tag that
          // HandleSent recorded. Skip it instead of decrypting and merging it
          // again on every pass after an upload. A conflict's server version
          // is never recorded there, so it always reaches the inbox.
          const auto saved =
              core->saved_change_tags_.find(ToString(record_id.recordName));
          if (saved != core->saved_change_tags_.end() &&
              record.recordChangeTag &&
              [saved->second isEqualToString:record.recordChangeTag]) {
            return;
          }
          *received = true;
          core->ReceiveFetchedRecord(record);
        };
    operation.recordWithIDWasDeletedBlock =
        ^(CKRecordID* record_id, CKRecordType record_type) {
          const auto core = weak.lock();
          if (!core) {
            return;
          }
          base::AutoLock guard(core->lock_);
          if (core->ZoneFetchCurrent(generation)) {
            *received = true;
            core->ReceiveFetchedDeletion(record_id, record_type);
          } else {
            *record_failed = true;
          }
        };
  }
  // Records of a page are received before its token, so persisting the inbox
  // together with the token never skips an undelivered record.
  operation.recordZoneChangeTokensUpdatedBlock =
      ^(CKRecordZoneID* zone_id, CKServerChangeToken* token,
        NSData* client_token) {
        const auto core = weak.lock();
        if (!core || !token || *record_failed) {
          return;
        }
        base::AutoLock guard(core->lock_);
        if (core->ZoneFetchCurrent(generation) &&
            (*received || ![token isEqual:core->zone_fetch_token_])) {
          core->zone_fetch_token_ = token;
          *received = !core->PersistInbox();
        }
      };
  operation.recordZoneFetchCompletionBlock =
      ^(CKRecordZoneID* zone_id, CKServerChangeToken* token,
        NSData* client_token, BOOL more_coming, NSError* error) {
        const auto core = weak.lock();
        if (!core) {
          return;
        }
        base::AutoLock guard(core->lock_);
        if (!core->ZoneFetchCurrent(generation)) {
          return;
        }
        bool changed = *received;
        if ([error.domain isEqualToString:CKErrorDomain] &&
            error.code == CKErrorChangeTokenExpired) {
          core->zone_fetch_token_ = nil;
          core->zone_fetch_refetch_ = true;  // Next pass reads everything.
          changed = true;
        } else if (!error && token && !*record_failed) {
          changed |= core->zone_fetch_refetch_ ||
                     ![token isEqual:core->zone_fetch_token_];
          core->zone_fetch_token_ = token;
          core->zone_fetch_refetch_ = false;
        } else if (IsCloudKitThrottle(error)) {
          *throttled = error;
        }
        if (changed) {
          core->PersistInbox();
        }
      };
  operation.fetchRecordZoneChangesCompletionBlock = ^(NSError* error) {
    if (const auto core = weak.lock()) {
      core->FinishZoneFetch(*throttled ? *throttled : error, generation,
                            baseline, for_download);
    }
  };
  [database addOperation:operation];
}

void CloudKitSyncProviderMac::Core::FinishZoneFetch(NSError* error,
                                                    uint64_t generation,
                                                    bool baseline,
                                                    bool for_download) {
  NSLog(@"AhoiSyncZoneFetch baseline=%d download=%d domain=%@ code=%ld",
        baseline, for_download,
        !error                                         ? @"none"
        : [error.domain isEqualToString:CKErrorDomain] ? @"CKErrorDomain"
                                                       : @"other",
        static_cast<long>(error.code));
  if (!for_download) {
    return;
  }
  // The engine's fetch already succeeded. A failed zone read (offline, zone
  // not created yet) leaves the pass as it was before this read existed; the
  // engine still reports zone loss through its own events. Only a server that
  // asks for less traffic is heard, or the next poll follows in seconds.
  CompleteDownload(IsCloudKitThrottle(error) ? error : nil, generation);
}

std::unique_ptr<CloudKitSyncProviderMac> CloudKitSyncProviderMac::Create(
    const CloudKitSyncConfigurationMac& configuration,
    const base::FilePath& state_path,
    std::unique_ptr<SyncPayloadCryptor> cryptor,
    bool bookmark_sync_enabled,
    SyncAuthorization profile_authorization,
    SettingAuthorizationSource setting_authorization) {
  if (!configuration.IsTransportConfigured() || !cryptor ||
      configuration.verified_key_sha256.size() != 64 ||
      !configuration.verified_key_authorization ||
      !configuration.verified_key_authorization.Run() ||
      !profile_authorization || !profile_authorization.Run()) {
    return nullptr;
  }
  if (@available(macOS 14.0, *)) {
    auto core = std::make_shared<Core>(
        configuration, state_path, std::move(cryptor), bookmark_sync_enabled,
        std::move(profile_authorization), std::move(setting_authorization));
    if (!core->Initialize()) {
      return nullptr;
    }
    return std::unique_ptr<CloudKitSyncProviderMac>(
        new CloudKitSyncProviderMac(std::move(core)));
  }
  return nullptr;
}

CloudKitSyncProviderMac::CloudKitSyncProviderMac(std::shared_ptr<Core> core)
    : core_(std::move(core)) {}

CloudKitSyncProviderMac::~CloudKitSyncProviderMac() {
  core_->Shutdown();
}

// Test-only construction deliberately skips CloudKit and cryptor setup. It
// exercises the same Core shutdown fence used by the production destructor.
std::unique_ptr<CloudKitSyncProviderMac>
CloudKitSyncProviderMac::CreateForTesting(const base::FilePath& state_path) {
  auto core = std::make_shared<Core>(CloudKitSyncConfigurationMac(), state_path,
                                     /*cryptor=*/nullptr,
                                     /*bookmark_sync_enabled=*/false,
                                     base::BindRepeating([] { return true; }));
  return std::unique_ptr<CloudKitSyncProviderMac>(
      new CloudKitSyncProviderMac(std::move(core)));
}

base::RepeatingCallback<bool()>
CloudKitSyncProviderMac::MakeDelayedCacheWriteForTesting() {
  return base::BindRepeating(
      [](std::shared_ptr<Core> core) { return core->PersistInboxForTesting(); },
      core_);
}

void CloudKitSyncProviderMac::Upload(std::vector<SyncChange> changes,
                                     UploadCallback callback) {
  core_->Upload(std::move(changes), std::move(callback));
}

void CloudKitSyncProviderMac::Download(std::string change_token,
                                       DownloadCallback callback) {
  core_->Download(std::move(change_token), std::move(callback));
}

void CloudKitSyncProviderMac::SetBookmarkSyncEnabled(bool enabled) {
  core_->SetBookmarkSyncEnabled(enabled);
}

void CloudKitSyncProviderMac::CancelPendingOperations() {
  core_->CancelPendingOperations();
}

bool CloudKitSyncProviderMac::SendBeforeExit(const SyncChange& change,
                                             base::TimeDelta timeout) {
  return core_->SendBeforeExit(change, timeout);
}

void CloudKitSyncProviderMac::SetIncomingCallback(IncomingCallback callback) {
  core_->SetIncomingCallback(std::move(callback));
}

void CloudKitSyncProviderMac::ReadPendingChanges(
    std::string change_token,
    SyncAuthorization authorization,
    DownloadCallback callback) {
  core_->ReadPendingChanges(std::move(change_token), std::move(authorization),
                            std::move(callback));
}

bool CloudKitSyncProviderMac::AcknowledgeDownloaded(
    std::string change_token,
    SyncAuthorization authorization) {
  return core_->AcknowledgeDownloaded(change_token, std::move(authorization));
}

SyncAuthorization CloudKitSyncProviderMac::GetDownloadAuthorization(
    const std::string& change_token) {
  return core_->GetDownloadAuthorization(change_token);
}

SyncAuthorization CloudKitSyncProviderMac::GetPermittedSettingSyncAuthorization(
    const base::Uuid& record_id) {
  return core_->GetSettingAuthorization(record_id);
}

BookmarkSyncAuthorization
CloudKitSyncProviderMac::GetBookmarkSyncAuthorization() {
  return core_->GetBookmarkSyncAuthorization();
}

SyncAuthorization CloudKitSyncProviderMac::GetTransportAuthorization() {
  return core_->GetTransportAuthorization();
}

bool CloudKitSyncProviderMac::IsBookmarkConsentRevoked() {
  return core_->IsBookmarkConsentRevoked();
}

bool CloudKitSyncProviderMac::IsAccountTransitionPending() {
  return core_->IsAccountTransitionPending();
}
std::string CloudKitSyncProviderMac::GetKeySetupIssue() {
  return core_->GetKeySetupIssue();
}
bool CloudKitSyncProviderMac::IsZoneRecoveryPending() {
  return core_->IsZoneRecoveryPending();
}
bool CloudKitSyncProviderMac::ConfirmAccountTransition(
    bool allow_local_upload) {
  return core_->ConfirmRecovery(true, allow_local_upload);
}

bool CloudKitSyncProviderMac::ConfirmZoneRecovery() {
  return core_->ConfirmRecovery(false, true);
}
}  // namespace ahoi::sync

#pragma clang diagnostic pop
