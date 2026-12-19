// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The bundled preinstall of uBlock Origin Classic (V2, ADR 0013): the pinned
// CRX ships inside the app bundle and every regular profile installs it from
// there at its first start, prompt-free and without any network request. The
// bundled bytes pass the same verifier as a download (complete-CRX SHA-256,
// CRX3 proof, signing-key hash, fixed ID and version) and the same MV2
// authorization commit; nothing here widens what Ahoi accepts.

#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/extensions/ubo_authorization.h"
#include "ahoi/browser/extensions/ubo_bundled_state.h"
#include "ahoi/browser/extensions/ubo_install_coordinator.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/one_shot_event.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/common/content_switches.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"

#if BUILDFLAG(IS_MAC)
#include "base/apple/foundation_util.h"
#endif

namespace ahoi::extensions {

namespace {

// Fixed by //third_party/ahoi_ubo:ubo_package_bundle_data and
// scripts/fetch-ubo.sh.
constexpr char kBundledPackageName[] = "ubo_classic.crx";

constexpr base::TimeDelta kBundledRetryDelay = base::Seconds(30);

base::FilePath DefaultBundledPackagePath() {
#if BUILDFLAG(IS_MAC)
  return base::apple::PathForFrameworkBundleResource(kBundledPackageName);
#else
  return base::FilePath();
#endif
}

// The coordinator deletes its package on every terminal path, so the
// read-only bundle file is never handed over itself.
std::optional<base::FilePath> CopyBundledPackage(base::FilePath source) {
  if (source.empty() || !base::PathExists(source)) {
    return std::nullopt;
  }
  base::FilePath copy;
  if (!base::CreateTemporaryFile(&copy)) {
    return std::nullopt;
  }
  if (!base::CopyFile(source, copy)) {
    base::DeleteFile(copy);
    return std::nullopt;
  }
  return copy;
}

void DeleteBundledCopy(base::FilePath path) {
  if (!path.empty()) {
    base::DeleteFile(path);
  }
}

}  // namespace

void UboService::SetBundledPackagePathForTesting(base::FilePath path) {
  bundled_package_path_for_testing_ = std::move(path);
  MaybeStartBundledPreinstall();
}

void UboService::StartBundledPreinstallForTesting() {
  MaybeStartBundledPreinstall();
}

bool UboService::IsBundledInstallPending() const {
  return bundled_decision_pending_ || bundled_install_;
}

void UboService::RefreshBundledState() {
  if (!profile_) {
    return;
  }
  const PrefService& prefs = *profile_->GetPrefs();
  status_.bundled_notice_pending = ReadUboBundledNoticePending(prefs);
  if (bundled_install_) {
    status_.bundled = UboBundledState::kInstalling;
  } else if (ReadUboBundledUserRemoved(prefs)) {
    status_.bundled = UboBundledState::kUserRemoved;
  } else if (status_.inventory.classic.installed && status_.authorized &&
             ReadUboBundledHandled(prefs)) {
    status_.bundled = UboBundledState::kInstalled;
  } else if (status_.bundled == UboBundledState::kInstalling ||
             status_.bundled == UboBundledState::kInstalled ||
             status_.bundled == UboBundledState::kUserRemoved) {
    status_.bundled = UboBundledState::kNotApplicable;
  }
}

void UboService::MaybeStartBundledPreinstall() {
  if (!profile_ || !profile_->IsRegularProfile() || !IsUboClassicEnabled() ||
      !config_.IsPinnedBootstrapProvisioned() || bundled_decision_pending_) {
    return;
  }
  // Test binaries carry the same app bundle; a silent real install there
  // would change every test profile. A test names its package explicitly.
  // Browser tests carry --test-type; unit tests do not, but their profiles
  // are TestingProfiles.
  if (!bundled_package_path_for_testing_ &&
      (profile_->AsTestingProfile() ||
       base::CommandLine::ForCurrentProcess()->HasSwitch(
           ::switches::kTestType))) {
    return;
  }
  // The registry is complete only once the extension system is ready;
  // deciding earlier would miss an installed copy.
  auto* system = ::extensions::ExtensionSystem::Get(profile_);
  if (!system) {
    return;
  }
  bundled_decision_pending_ = true;
  system->ready().Post(
      FROM_HERE, base::BindOnce(&UboService::RunBundledPreinstallDecision,
                                weak_factory_.GetWeakPtr()));
}

void UboService::RunBundledPreinstallDecision() {
  bundled_decision_pending_ = false;
  if (!profile_) {
    return;
  }
  if (IsBusy()) {
    // Another operation (a catalog check, a one-click install) runs; decide
    // again once it is over instead of skipping this start.
    bundled_retry_timer_.Start(
        FROM_HERE, kBundledRetryDelay,
        base::BindOnce(&UboService::RunBundledPreinstallDecision,
                       weak_factory_.GetWeakPtr()));
    Publish();
    return;
  }
  RefreshInstalledState();
  RecomputeLiteMigrationState();
  const PrefService& prefs = *profile_->GetPrefs();
  const base::FilePath path =
      bundled_package_path_for_testing_.value_or(DefaultBundledPackagePath());
  auto* ext_prefs = ::extensions::ExtensionPrefs::Get(profile_);
  const bool classic_disabled_for_mv2 =
      ext_prefs &&
      ext_prefs->HasDisableReason(
          kUboClassicExtensionId,
          ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION);
  const UboBundledAction action = DecideUboBundledAction({
      .classic_enabled = true,
      .bundle_provisioned = !path.empty(),
      .user_removed = ReadUboBundledUserRemoved(prefs),
      .classic_installed = status_.inventory.classic.installed,
      .classic_authorized = status_.authorized,
      .former_classic_installed =
          status_.inventory.former_classic_web_store.installed,
      .handled_before = ReadUboBundledHandled(prefs),
      .handled_version_matches_current =
          ReadUboBundledHandledMatchesCurrent(prefs),
      .classic_disabled_for_mv2 = classic_disabled_for_mv2,
      .new_profile = profile_->IsNewProfile(),
  });
  switch (action) {
    case UboBundledAction::kNone:
      // A build without the package in its bundle shows that as an error in
      // the settings; it never falls back to a download.
      if (path.empty() && !ReadUboBundledUserRemoved(prefs) &&
          !status_.inventory.classic.installed) {
        status_.bundled = UboBundledState::kMissing;
      }
      break;
    case UboBundledAction::kRecordHandled:
      WriteUboBundledHandled(profile_->GetPrefs(), /*notice_pending=*/false);
      break;
    case UboBundledAction::kReauthorize:
      StartBundledInstall(/*with_notice=*/false, /*reauthorize=*/true);
      return;
    case UboBundledAction::kConflict:
      status_.bundled = UboBundledState::kConflict;
      Publish();
      return;
    case UboBundledAction::kInstall:
      StartBundledInstall(/*with_notice=*/false);
      return;
    case UboBundledAction::kInstallWithNotice:
      StartBundledInstall(/*with_notice=*/true);
      return;
  }
  RefreshBundledState();
  Publish();
}

void UboService::StartBundledInstall(bool with_notice, bool reauthorize) {
  if (!profile_ || IsBusy() || !config_.IsPinnedBootstrapProvisioned()) {
    return;
  }
  const base::FilePath source =
      bundled_package_path_for_testing_.value_or(DefaultBundledPackagePath());
  ++operation_generation_;
  DeletePreparedPackage();
  bundled_install_ = true;
  bundled_reauthorize_ = reauthorize;
  bundled_notice_ = with_notice;
  status_.catalog = GetPinnedUboBootstrapCatalogEntry();
  status_.state = UboServiceState::kVerifyingPackage;
  status_.error = UboServiceError::kNone;
  status_.bundled = UboBundledState::kInstalling;
  Publish();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(&CopyBundledPackage, source),
      base::BindOnce(&UboService::OnBundledPackageCopied,
                     weak_factory_.GetWeakPtr(), operation_generation_));
}

void UboService::OnBundledPackageCopied(uint64_t operation_generation,
                                        std::optional<base::FilePath> copy) {
  if (operation_generation != operation_generation_ || !bundled_install_ ||
      status_.state != UboServiceState::kVerifyingPackage) {
    if (copy) {
      base::ThreadPool::PostTask(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
          base::BindOnce(&DeleteBundledCopy, std::move(*copy)));
    }
    return;
  }
  if (!copy) {
    FailBundledInstall(UboBundledState::kMissing,
                       UboServiceError::kInvalidPackage);
    return;
  }
  prepared_package_ = std::move(*copy);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(verifier_, *status_.catalog, prepared_package_),
      base::BindOnce(&UboService::OnBundledPackageVerified,
                     weak_factory_.GetWeakPtr(), operation_generation));
}

void UboService::OnBundledPackageVerified(
    uint64_t operation_generation,
    base::expected<VerifiedUboPackage, UboVerificationError> result) {
  if (operation_generation != operation_generation_ || !bundled_install_ ||
      status_.state != UboServiceState::kVerifyingPackage) {
    return;
  }
  if (!result.has_value() || !status_.catalog ||
      result->extension_id != status_.catalog->extension_id ||
      result->package_sha256 != status_.catalog->package_sha256 ||
      result->crx_public_key_sha256 != status_.catalog->crx_public_key_sha256) {
    // A changed or damaged bundle file is rejected; nothing is installed and
    // settings show the error (V2, AK6).
    FailBundledInstall(UboBundledState::kRejected,
                       UboServiceError::kInvalidPackage);
    return;
  }
  if (bundled_reauthorize_) {
    CompleteBundledReauthorization(*result);
    return;
  }
  // Recheck after the asynchronous work: the user may have installed or
  // removed a copy meanwhile.
  RefreshInstalledState();
  if (status_.inventory.classic.installed ||
      status_.inventory.former_classic_web_store.installed ||
      ReadUboBundledUserRemoved(*profile_->GetPrefs())) {
    DeletePreparedPackage();
    ResetUserInstallTracking();
    status_.state = status_.authorized ? UboServiceState::kUpToDate
                                       : UboServiceState::kIdle;
    RefreshBundledState();
    Publish();
    return;
  }
  status_.state = UboServiceState::kInstalling;
  Publish();
  base::FilePath package = std::move(prepared_package_);
  install_operation_ = InstallBundledUboPackage(
      profile_, *status_.catalog, std::move(package),
      base::BindOnce(&UboService::OnInstallComplete,
                     weak_factory_.GetWeakPtr()));
}

void UboService::CompleteBundledReauthorization(
    const VerifiedUboPackage& package) {
  bundled_reauthorize_ = false;
  DeletePreparedPackage();
  RefreshInstalledState();
  const PrefService& prefs = *profile_->GetPrefs();
  if (ReadUboBundledUserRemoved(prefs)) {
    ResetUserInstallTracking();
    status_.state = status_.authorized ? UboServiceState::kUpToDate
                                       : UboServiceState::kIdle;
    RefreshBundledState();
    Publish();
    return;
  }
  if (status_.inventory.former_classic_web_store.installed) {
    FailBundledInstall(UboBundledState::kConflict,
                       UboServiceError::kConflictingExtension);
    return;
  }
  auto* registry = ::extensions::ExtensionRegistry::Get(profile_);
  const ::extensions::Extension* installed =
      registry ? registry->GetInstalledExtension(kUboClassicExtensionId)
               : nullptr;
  if (!installed) {
    ResetUserInstallTracking();
    status_.state = UboServiceState::kIdle;
    RefreshBundledState();
    Publish();
    return;
  }
  if (status_.authorized) {
    ResetUserInstallTracking();
    status_.state = UboServiceState::kUpToDate;
    RefreshBundledState();
    Publish();
    return;
  }
  auto* ext_prefs = ::extensions::ExtensionPrefs::Get(profile_);
  if (!ReadUboBundledHandledMatchesCurrent(prefs) || !ext_prefs ||
      !ext_prefs->HasDisableReason(
          kUboClassicExtensionId,
          ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION)) {
    FailBundledInstall(UboBundledState::kConflict,
                       UboServiceError::kConflictingExtension);
    return;
  }
  auto authorization = BeginUboInstallAuthorization(profile_->GetPrefs(),
                                                    *status_.catalog, package);
  if (!authorization.has_value()) {
    FailBundledInstall(UboBundledState::kConflict,
                       UboServiceError::kConflictingExtension);
    return;
  }
  auto committed = authorization.value()->Commit(*installed);
  authorization.value().reset();
  if (!committed.has_value()) {
    FailBundledInstall(UboBundledState::kConflict,
                       UboServiceError::kConflictingExtension);
    return;
  }
  if (auto* registrar = ::extensions::ExtensionRegistrar::Get(profile_)) {
    registrar->RemoveDisableReasonAndMaybeEnable(
        kUboClassicExtensionId,
        ::extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION);
  }
  ResetUserInstallTracking();
  RefreshInstalledState();
  RecomputeLiteMigrationState();
  MaybeStartPeriodicChecks();
  status_.state =
      status_.authorized ? UboServiceState::kUpToDate : UboServiceState::kIdle;
  status_.error = UboServiceError::kNone;
  RefreshBundledState();
  Publish();
}

void UboService::FailBundledInstall(UboBundledState state,
                                    UboServiceError error) {
  bundled_reauthorize_ = false;
  SetError(error);
  status_.bundled = state;
  Publish();
}

void UboService::RestoreBundledUbo() {
  if (!profile_ || IsBusy()) {
    return;
  }
  WriteUboBundledUserRemoved(profile_->GetPrefs(), false);
  RefreshInstalledState();
  if (status_.inventory.classic.installed) {
    RefreshBundledState();
    Publish();
    return;
  }
  if (status_.inventory.former_classic_web_store.installed) {
    status_.bundled = UboBundledState::kConflict;
    Publish();
    return;
  }
  // The user asked for it in settings; no notice follows.
  StartBundledInstall(/*with_notice=*/false);
}

void UboService::RemoveBundledUbo() {
  if (!profile_) {
    return;
  }
  ClearUboBundledNoticePending(profile_->GetPrefs());
  // Set first: the uninstall callback marks it again, but a failed uninstall
  // must still never reinstall against the user's choice. The notice that
  // asked is already acknowledged, so the choice is never dropped.
  WriteUboBundledUserRemoved(profile_->GetPrefs(), true);
  if (install_operation_ || lite_removal_in_progress_) {
    // An install or the Lite removal is committing; uninstall right after.
    bundled_removal_deferred_ = true;
    RefreshBundledState();
    Publish();
    return;
  }
  RefreshInstalledState();
  if (IsBusy()) {
    // A catalog check, download or verification is still in flight; the
    // user's removal wins over it.
    ++operation_generation_;
    bundled_reauthorize_ = false;
    ResetUserInstallTracking();
    if (network_) {
      network_->Cancel();
    }
    DeletePreparedPackage();
    status_.state = status_.authorized ? UboServiceState::kUpToDate
                                       : UboServiceState::kIdle;
    status_.error = UboServiceError::kNone;
  }
  auto* registrar = ::extensions::ExtensionRegistrar::Get(profile_);
  if (registrar && status_.inventory.classic.installed) {
    std::u16string error;
    registrar->UninstallExtension(kUboClassicExtensionId,
                                  ::extensions::UNINSTALL_REASON_USER_INITIATED,
                                  &error);
  }
  RefreshBundledState();
  Publish();
}

void UboService::MaybeRunDeferredBundledRemoval() {
  if (!bundled_removal_deferred_) {
    return;
  }
  bundled_removal_deferred_ = false;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&UboService::RemoveBundledUbo,
                                weak_factory_.GetWeakPtr()));
}

void UboService::AcknowledgeBundledNotice() {
  if (!profile_) {
    return;
  }
  ClearUboBundledNoticePending(profile_->GetPrefs());
  RefreshBundledState();
  Publish();
}

}  // namespace ahoi::extensions
