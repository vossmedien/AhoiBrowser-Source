// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Terminal handling for both user-requested and bundled uBlock Origin
// installations. Keeping it separate makes the service lifecycle readable
// while preserving one verification and migration path for every install.

#include "ahoi/browser/extensions/ubo_service.h"

#include <optional>

#include "ahoi/browser/extensions/ubo_authorization.h"
#include "ahoi/browser/extensions/ubo_bundled_state.h"
#include "ahoi/browser/extensions/ubo_migration_state.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

namespace ahoi::extensions {

void UboService::OnInstallComplete(UboInstallResult result) {
  RetireInstallOperation();
  MaybeRunDeferredBundledRemoval();
  const bool bundled = bundled_install_;
  const bool bundled_notice = bundled_notice_;
  const bool record_fresh_migration =
      (one_click_install_in_progress_ && fresh_classic_install_) || bundled;
  ResetUserInstallTracking();
  auto fail = [&](UboServiceError error) {
    if (bundled) {
      status_.bundled = UboBundledState::kFailed;
    }
    SetError(error);
  };
  if (!result.has_value()) {
    fail(result.error() == UboVerificationError::kRollback
             ? UboServiceError::kRollback
             : UboServiceError::kInstallFailed);
    return;
  }
  if (!RefreshInstalledState()) {
    fail(UboServiceError::kInstallFailed);
    return;
  }
  const std::optional<UboAuthorizationState> installed_authorization =
      ReadCommittedUboAuthorization(*profile_->GetPrefs());
  if (!status_.catalog || !installed_authorization ||
      installed_authorization->extension_id != status_.catalog->extension_id ||
      installed_authorization->version != status_.catalog->version ||
      installed_authorization->package_sha256 !=
          status_.catalog->package_sha256 ||
      installed_authorization->crx_public_key_sha256 !=
          status_.catalog->crx_public_key_sha256 ||
      status_.installed_version != status_.catalog->version.GetString()) {
    fail(UboServiceError::kInstallFailed);
    return;
  }
  status_.state = UboServiceState::kInstalled;
  status_.error = UboServiceError::kNone;
  if (bundled) {
    WriteUboBundledHandled(profile_->GetPrefs(), bundled_notice);
    status_.bundled = UboBundledState::kInstalled;
    status_.bundled_notice_pending =
        ReadUboBundledNoticePending(*profile_->GetPrefs());
  }
  bool migration_write_failed = false;
  if (record_fresh_migration && status_.inventory.lite.installed) {
    if (!WriteUboPersistedMigrationState(
            profile_->GetPrefs(), *installed_authorization, process_token_)) {
      status_.lite_migration = UboLiteMigrationState::kBlocked;
      status_.error = UboServiceError::kMigrationStateWriteFailed;
      migration_write_failed = true;
    }
  }
  if (!migration_write_failed) {
    RecomputeLiteMigrationState();
  }
  MaybeStartPeriodicChecks();
  Publish();
}

}  // namespace ahoi::extensions
