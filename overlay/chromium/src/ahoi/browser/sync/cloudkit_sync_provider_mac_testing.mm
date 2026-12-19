// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac_internal.h"

namespace ahoi::sync {

void CloudKitSyncProviderMac::Core::LoadInboxForTesting() {
  base::AutoLock guard(lock_);
  LoadInbox();
  HydrateDeferredBookmarks();
  HydrateDeferredSettings();
}

void CloudKitSyncProviderMac::Core::ReceiveRecordForTesting(CKRecord* record) {
  base::AutoLock guard(lock_);
  if (shutting_down_ || account_transition_pending_) {
    return;
  }
  ReceiveFetchedRecord(record);
  PersistInbox();
}

void CloudKitSyncProviderMac::Core::ReadCachedChangesForTesting(
    std::string token,
    DownloadCallback callback) {
  uint64_t generation;
  {
    base::AutoLock guard(lock_);
    AcknowledgeLastDelivery(token);
    HydrateDeferredBookmarks();
    HydrateDeferredSettings();
    generation = transport_generation_;
    download_base_token_ = std::move(token);
    download_callback_ = std::move(callback);
  }
  CompleteDownload(nil, generation);
}

void CloudKitSyncProviderMac::Core::AccountChangedForTesting() {
  base::AutoLock guard(lock_);
  ResetAccountState();
}

void CloudKitSyncProviderMac::Core::AccountSignedInForTesting(
    CKRecordID* current_user) {
  base::AutoLock guard(lock_);
  if (@available(macOS 14.0, *)) {
    HandleAccountChange(CKSyncEngineAccountChangeTypeSignIn, nil, current_user);
  }
}

base::RepeatingCallback<bool()>
CloudKitSyncProviderMac::Core::MakeDelayedRecordDeliveryForTesting(
    CKRecord* record) {
  base::AutoLock guard(lock_);
  const std::string key = ToString(record.recordID.recordName);
  pending_records_[key] = record;
  // A delayed SDK request is only ever for a mutation of the current upload
  // page (UploadKeyAuthorized); model that page as Upload() would.
  const std::optional<EntityType> type =
      EntityTypeForDataClass(record[@"dataClass"]);
  const base::Uuid entity_id = base::Uuid::ParseLowercase(key);
  if (type && entity_id.is_valid()) {
    pending_mutations_[key] = {{.mutation_id = "delayed-delivery-" + key,
                                .entity_type = *type,
                                .entity_id = entity_id}};
  }
  upload_generation_ = transport_generation_;
  return base::BindRepeating(
      [](std::weak_ptr<Core> weak, std::string key, uint64_t generation) {
        const auto core = weak.lock();
        return core && core->PendingRecordForGeneration(key, generation) != nil;
      },
      weak_from_this(), key, transport_generation_);
}

std::unique_ptr<CloudKitSyncProviderMac>
CloudKitSyncProviderMac::CreateForConsentTesting(
    const base::FilePath& path,
    std::unique_ptr<SyncPayloadCryptor> cryptor,
    bool enabled,
    std::string verified_account_record_name,
    SettingAuthorizationSource setting_authorization) {
  CloudKitSyncConfigurationMac configuration;
  if (!verified_account_record_name.empty()) {
    configuration.verified_account_record_name =
        std::move(verified_account_record_name);
    configuration.verified_key_sha256 = std::string(64, 'a');
    configuration.verified_key_authorization =
        base::BindRepeating([] { return true; });
  }
  auto core = std::make_shared<Core>(
      configuration, path, std::move(cryptor), enabled,
      base::BindRepeating([] { return true; }),
      std::move(setting_authorization));
  core->LoadInboxForTesting();
  return std::unique_ptr<CloudKitSyncProviderMac>(
      new CloudKitSyncProviderMac(std::move(core)));
}

void CloudKitSyncProviderMac::ReceiveRecordForTesting(CKRecord* record) {
  core_->ReceiveRecordForTesting(record);
}

void CloudKitSyncProviderMac::ReadCachedChangesForTesting(
    std::string token,
    DownloadCallback callback) {
  core_->ReadCachedChangesForTesting(std::move(token), std::move(callback));
}

void CloudKitSyncProviderMac::AccountChangedForTesting() {
  core_->AccountChangedForTesting();
}

void CloudKitSyncProviderMac::AccountSignedInForTesting(
    CKRecordID* current_user) {
  core_->AccountSignedInForTesting(current_user);
}

base::RepeatingCallback<bool()>
CloudKitSyncProviderMac::MakeDelayedRecordDeliveryForTesting(CKRecord* record) {
  return core_->MakeDelayedRecordDeliveryForTesting(record);
}

}  // namespace ahoi::sync
#pragma clang diagnostic pop
