// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <utility>

#include "ahoi/browser/sync/profile_sync_backend.h"
#include "ahoi/browser/sync/sync_pump.h"
#include "base/functional/bind.h"
#if BUILDFLAG(IS_MAC)
#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_key_bootstrap_mac.h"
#include "ahoi/browser/sync/cloudkit_sync_provider_mac.h"
#endif

namespace ahoi::sync {

void ProfileSyncBackend::SetIncomingStateCallback(
    base::RepeatingCallback<void(std::optional<SyncStateSnapshot>,
                                 SyncAuthorization)> callback) {
  incoming_state_callback_ = std::move(callback);
}

void ProfileSyncBackend::OnIncomingApplied(SyncAuthorization authorization) {
  if (ProfileScopeActive() && transport_enabled_ && incoming_state_callback_ &&
      authorization && authorization.Run()) {
    incoming_state_callback_.Run(CurrentState(), std::move(authorization));
  }
}

bool ProfileSyncBackend::RetrySyncKeySetup() {
#if BUILDFLAG(IS_MAC)
  if (!ProfileScopeActive() || !transport_enabled_ || !store_ ||
      (key_bootstrap_ && key_bootstrap_->pending()) ||
      key_setup_issue_ == "key_setup_account_changed" ||
      (provider_ && (provider_->IsAccountTransitionPending() ||
                     provider_->IsZoneRecoveryPending()))) {
    return false;
  }
  pump_.reset();
  provider_.reset();
  key_bootstrap_.reset();
  InitializeProviderIfAvailable();
  return key_bootstrap_ != nullptr;
#else
  return false;
#endif
}

std::optional<std::array<uint8_t, 32>> ProfileSyncBackend::ReadDeviceLinkKey()
    const {
#if BUILDFLAG(IS_MAC)
  if (ProfileScopeActive() && transport_enabled_ && provider_ &&
      device_link_authorization_ && device_link_authorization_.Run()) {
    return device_link_key_;
  }
#endif
  return std::nullopt;
}

void ProfileSyncBackend::InitializeProviderIfAvailable() {
  if (!ProfileScopeActive() || !transport_enabled_ || !store_ || provider_) {
    return;
  }
#if BUILDFLAG(IS_MAC)
  // The main namespace resolves exactly to the bundle configuration; a
  // separated Workspace only ever to its own zone and key account.
  std::optional<CloudKitSyncConfigurationMac> configuration =
      CloudKitSyncConfigurationMac::FromMainBundle(sync_namespace_);
  if (!configuration) {
    return;
  }
  if (key_bootstrap_) {
    return;
  }
  key_setup_issue_ = "key_setup_in_progress";
  key_bootstrap_ = CloudKitSyncKeyBootstrapMac::Start(
      *configuration, profile_authorization_,
      base::BindRepeating(&ProfileSyncBackend::OnKeyBootstrapResult,
                          weak_ptr_factory_.GetWeakPtr()));
#endif
}

#if BUILDFLAG(IS_MAC)
void ProfileSyncBackend::OnKeyBootstrapResult(
    MacSyncKeyBootstrapResult result) {
  if (!ProfileScopeActive() || !transport_enabled_ || !store_) {
    return;
  }
  key_setup_issue_ = result.issue;
  auto configuration = std::move(result.configuration);
  if (!configuration.IsTransportConfigured() || !result.cryptor ||
      !result.authorization || !result.authorization.Run()) {
    // Keep an existing provider alive to persist its account-change/recovery
    // event. Its permanently revoked key lease already fences domain traffic.
    auto waiting = std::exchange(key_setup_waiters_, {});
    for (auto& callback : waiting) {
      std::move(callback).Run(CurrentState());
    }
    return;
  }
  configuration.verified_key_sha256 = result.key_sha256;
  device_link_key_ = result.cryptor->DeriveLinkKey();
  device_link_authorization_ = result.authorization;
  configuration.verified_key_authorization = std::move(result.authorization);
  provider_ = CloudKitSyncProviderMac::Create(
      configuration,
      database_path_.DirName().AppendASCII("cksync-format3.state"),
      std::move(result.cryptor), bookmark_sync_enabled_, profile_authorization_,
      setting_authorization_);
  if (provider_) {
    if (provider_->IsBookmarkConsentRevoked()) {
      bookmark_sync_enabled_ = false;
    }
    // A former provider-free projection cannot inherit a newly available
    // provider/account's permission merely because local opt-in stayed true.
    ResetBookmarkAuthorizationScope(bookmark_sync_enabled_);
    pump_ = std::make_unique<SyncPump>(
        store_.get(), provider_.get(),
        SyncPump::Options{.bookmark_sync_enabled = bookmark_sync_enabled_});
    pump_->SetIncomingAppliedCallback(
        base::BindRepeating(&ProfileSyncBackend::OnIncomingApplied,
                            weak_ptr_factory_.GetWeakPtr()));
  } else {
    key_setup_issue_ = "key_setup_provider_unavailable";
  }
  auto waiting = std::exchange(key_setup_waiters_, {});
  if (!waiting.empty()) {
    SyncNow(base::BindOnce(
        [](std::vector<base::OnceCallback<void(
               std::optional<SyncStateSnapshot>)>> callbacks,
           std::optional<SyncStateSnapshot> snapshot) {
          for (auto& callback : callbacks) {
            std::move(callback).Run(snapshot);
          }
        },
        std::move(waiting)));
  }
}
#endif

}  // namespace ahoi::sync
