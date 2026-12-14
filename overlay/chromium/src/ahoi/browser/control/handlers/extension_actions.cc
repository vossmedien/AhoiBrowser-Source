// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/extension_actions.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/extensions/native_extension_setup_inventory.h"
#include "ahoi/browser/extensions/ubo_authorization.h"
#include "ahoi/browser/extensions/ubo_extension_inventory.h"
#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "ahoi/browser/extensions/webstore_silent_installer.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/logging.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"

namespace ahoi::control {
namespace {

// Chromium's current IDs are 32 characters. The bound only rejects absurd input
// before it reaches the registry; real IDs are validated by their lookup.
constexpr size_t kMaxExtensionIdLength = 128;

// The only two install sources the control surface knows. They are routing
// labels, never URLs or package bytes.
constexpr char kSourceVerifiedUboClassic[] = "verified_ubo_classic";
constexpr char kSourceStore[] = "store";

bool IsSupportedProfile(Profile* profile) {
  return profile && profile->IsRegularProfile() && !profile->IsOffTheRecord();
}

ControlResult UnsupportedProfile() {
  return ControlResult::Error(
      "unsupported",
      "extension control requires a regular, non-private profile");
}

ControlResult ExtensionSystemUnavailable() {
  return ControlResult::Error("unsupported",
                              "the extension system is not available");
}

const std::string* ReadExtensionId(const ControlParams& params) {
  const std::string* id = params.FindString("extensionId");
  if (!id || id->empty() || id->size() > kMaxExtensionIdLength) {
    return nullptr;
  }
  return id;
}

::extensions::ManagementPolicy* ManagementPolicyFor(Profile* profile) {
  ::extensions::ExtensionSystem* system =
      ::extensions::ExtensionSystem::Get(profile);
  return system ? system->management_policy() : nullptr;
}

// Component extensions implement the browser itself. Chromium hides them from
// the user-facing extension list, and an `admin` token must not be able to
// disable or remove them.
bool IsComponentLocation(::extensions::mojom::ManifestLocation location) {
  return location == ::extensions::mojom::ManifestLocation::kComponent ||
         location == ::extensions::mojom::ManifestLocation::kExternalComponent;
}

const char* LocationName(::extensions::mojom::ManifestLocation location) {
  switch (location) {
    case ::extensions::mojom::ManifestLocation::kInvalidLocation:
      return "invalid";
    case ::extensions::mojom::ManifestLocation::kInternal:
      return "internal";
    case ::extensions::mojom::ManifestLocation::kExternalPref:
      return "external_pref";
    case ::extensions::mojom::ManifestLocation::kExternalRegistry:
      return "external_registry";
    case ::extensions::mojom::ManifestLocation::kUnpacked:
      return "unpacked";
    case ::extensions::mojom::ManifestLocation::kComponent:
      return "component";
    case ::extensions::mojom::ManifestLocation::kExternalPrefDownload:
      return "external_pref_download";
    case ::extensions::mojom::ManifestLocation::kExternalPolicyDownload:
      return "external_policy_download";
    case ::extensions::mojom::ManifestLocation::kCommandLine:
      return "command_line";
    case ::extensions::mojom::ManifestLocation::kExternalPolicy:
      return "external_policy";
    case ::extensions::mojom::ManifestLocation::kExternalComponent:
      return "external_component";
  }
  return "unknown";
}

// Coarse provenance for everything that is neither the verified Classic build
// nor a Web Store install.
const char* CoarseSourceName(::extensions::mojom::ManifestLocation location) {
  switch (location) {
    case ::extensions::mojom::ManifestLocation::kInvalidLocation:
      return "unknown";
    case ::extensions::mojom::ManifestLocation::kInternal:
      return "internal";
    case ::extensions::mojom::ManifestLocation::kExternalPref:
    case ::extensions::mojom::ManifestLocation::kExternalPrefDownload:
    case ::extensions::mojom::ManifestLocation::kExternalRegistry:
      return "external";
    case ::extensions::mojom::ManifestLocation::kUnpacked:
      return "unpacked";
    case ::extensions::mojom::ManifestLocation::kComponent:
    case ::extensions::mojom::ManifestLocation::kExternalComponent:
      return "component";
    case ::extensions::mojom::ManifestLocation::kExternalPolicy:
    case ::extensions::mojom::ManifestLocation::kExternalPolicyDownload:
      return "policy";
    case ::extensions::mojom::ManifestLocation::kCommandLine:
      return "command_line";
  }
  return "unknown";
}

// The product's own provenance rule. `verified_ubo_classic` is only reported
// while a committed uBO authorization matches the installed extension, so an
// internal package that merely reuses the ID is never advertised as verified.
const char* SourceName(Profile* profile,
                       const ::extensions::Extension& extension) {
  const std::optional<::ahoi::sync::ExtensionInstallSource> provenance =
      ::ahoi::extensions::ReadNativeExtensionInstallSource(profile, extension);
  if (provenance ==
      ::ahoi::sync::ExtensionInstallSource::kPinnedUblockClassic) {
    return kSourceVerifiedUboClassic;
  }
  if (extension.from_webstore()) {
    return kSourceStore;
  }
  return CoarseSourceName(extension.location());
}

// The three uBO identities stay distinct; only the pinned Classic build is a
// product install target.
struct ClassicState {
  bool installed = false;
  bool authorized = false;
  bool enabled = false;
  bool ready = false;
};

ClassicState ReadClassicState(Profile* profile) {
  ClassicState state;
  ::extensions::ExtensionRegistry* registry =
      ::extensions::ExtensionRegistry::Get(profile);
  if (!registry) {
    return state;
  }
  const ::ahoi::extensions::UboExtensionState classic =
      ::ahoi::extensions::ReadUboExtensionInventory(*registry).classic;
  state.installed = classic.installed;
  state.enabled = classic.enabled;
  state.ready = classic.ready;
  if (!state.installed) {
    return state;
  }
  const ::extensions::Extension* extension = registry->GetInstalledExtension(
      ::ahoi::extensions::kUboClassicExtensionId);
  PrefService* prefs = profile->GetPrefs();
  if (!extension || !prefs) {
    return state;
  }
  state.authorized =
      ::ahoi::extensions::ReadCommittedUboAuthorization(*prefs).has_value() &&
      ::ahoi::extensions::IsUboManifestV2ExtensionAllowed(*prefs, *extension);
  return state;
}

// A committed Classic install that is not running yet (enabled and ready) needs
// a restart: the MV2 exception is applied when the extension loads. An
// authorized install that Chromium kept disabled is included, because only a
// fresh load re-applies the exception. This is the only restart signal the
// control surface reports; the Lite-migration restart stays a product-UI
// decision.
bool RequiresRestart(const ClassicState& classic) {
  return classic.installed && classic.authorized &&
         !(classic.enabled && classic.ready);
}

const char* ServiceStateName(::ahoi::extensions::UboServiceState state) {
  switch (state) {
    case ::ahoi::extensions::UboServiceState::kUnprovisioned:
      return "unprovisioned";
    case ::ahoi::extensions::UboServiceState::kIdle:
      return "idle";
    case ::ahoi::extensions::UboServiceState::kCheckingCatalog:
      return "checking_catalog";
    case ::ahoi::extensions::UboServiceState::kCatalogReady:
      return "catalog_ready";
    case ::ahoi::extensions::UboServiceState::kDownloadingPackage:
      return "downloading_package";
    case ::ahoi::extensions::UboServiceState::kVerifyingPackage:
      return "verifying_package";
    case ::ahoi::extensions::UboServiceState::kPackageReady:
      return "package_ready";
    case ::ahoi::extensions::UboServiceState::kInstalling:
      return "installing";
    case ::ahoi::extensions::UboServiceState::kInstalled:
      return "installed";
    case ::ahoi::extensions::UboServiceState::kUpToDate:
      return "up_to_date";
    case ::ahoi::extensions::UboServiceState::kUpdateAvailable:
      return "update_available";
    case ::ahoi::extensions::UboServiceState::kError:
      return "error";
  }
  return "unknown";
}

// Maps the product's error to the schema catalog. A rejected package is the
// verifier's verdict, never a guess made here.
ControlResult ServiceErrorResult(::ahoi::extensions::UboServiceError error) {
  using ::ahoi::extensions::UboServiceError;
  switch (error) {
    case UboServiceError::kInvalidPackage:
    case UboServiceError::kRollback:
      return ControlResult::Error(
          "package_rejected",
          "the uBlock Origin package failed the product's verification");
    case UboServiceError::kUnprovisioned:
      return ControlResult::Error(
          "unsupported",
          "the verified uBlock Origin install is not provisioned");
    case UboServiceError::kProfileUnavailable:
      return ControlResult::Error(
          "unsupported",
          "the uBlock Origin install needs a regular profile and an open tab");
    case UboServiceError::kConflictingExtension:
      return ControlResult::Error(
          "unsupported",
          "another uBlock Origin identity is installed; remove it first");
    case UboServiceError::kBusy:
      return ControlResult::Error(
          "job_failed", "an uBlock Origin install is already running");
    case UboServiceError::kOffline:
    case UboServiceError::kRedirect:
    case UboServiceError::kResponseTooLarge:
    case UboServiceError::kUnexpectedResponse:
    case UboServiceError::kInvalidCatalog:
    case UboServiceError::kInstallFailed:
    case UboServiceError::kMigrationStateInvalid:
    case UboServiceError::kMigrationStateWriteFailed:
    case UboServiceError::kLiteRemovalFailed:
      return ControlResult::Error("job_failed",
                                  "the uBlock Origin install did not complete");
    case UboServiceError::kNone:
      break;
  }
  return ControlResult::Error("job_failed",
                              "the uBlock Origin install did not complete");
}

// The service's own busy gate, read from its public status: a second start
// while a download, verification, install or Lite removal is running would be a
// silent no-op there, so the caller gets an error instead.
bool IsServiceBusy(const ::ahoi::extensions::UboServiceStatus& status) {
  using ::ahoi::extensions::UboServiceState;
  if (status.one_click_install_in_progress ||
      status.lite_migration ==
          ::ahoi::extensions::UboLiteMigrationState::kRemovingLite) {
    return true;
  }
  switch (status.state) {
    case UboServiceState::kCheckingCatalog:
    case UboServiceState::kDownloadingPackage:
    case UboServiceState::kVerifyingPackage:
    case UboServiceState::kInstalling:
      return true;
    case UboServiceState::kUnprovisioned:
    case UboServiceState::kIdle:
    case UboServiceState::kCatalogReady:
    case UboServiceState::kPackageReady:
    case UboServiceState::kInstalled:
    case UboServiceState::kUpToDate:
    case UboServiceState::kUpdateAvailable:
    case UboServiceState::kError:
      return false;
  }
  return false;
}

base::DictValue PinnedInstallResult(const ClassicState& classic,
                                    std::string_view state) {
  base::DictValue result;
  result.Set("extensionId",
             std::string(::ahoi::extensions::kUboClassicExtensionId));
  result.Set("source", std::string(kSourceVerifiedUboClassic));
  result.Set("installed", classic.installed);
  result.Set("requiresRestart", RequiresRestart(classic));
  result.Set("state", std::string(state));
  return result;
}

// Chromium's permission prompt is owned by a tab, and the product path rejects
// every install that has none. The control surface never creates a tab: that is
// a visible UI action the caller must request explicitly.
content::WebContents* FindPromptHost(Profile* profile) {
  ProfileBrowserCollection* collection =
      ProfileBrowserCollection::GetForProfile(profile);
  if (!collection) {
    return nullptr;
  }
  BrowserWindowInterface* browser = collection->FindTabbedBrowser();
  if (!browser || !browser->GetTabStripModel()) {
    return nullptr;
  }
  return browser->GetTabStripModel()->GetActiveWebContents();
}

// The verified uBO Classic product path. `silent` only replaces Chromium's
// permission prompt; the service still downloads, hashes, proves and commits.
// Chromium still needs a tab of this profile for the transaction.
ControlResult InstallUboClassic(Profile* profile, bool silent) {
  if (!::ahoi::extensions::IsUboClassicEnabled()) {
    return ControlResult::Error(
        "unsupported",
        "uBlock Origin Classic support is disabled in this build");
  }

  const ClassicState classic = ReadClassicState(profile);
  if (classic.installed && classic.authorized) {
    return ControlResult::Success(PinnedInstallResult(classic, "installed"));
  }
  if (classic.installed) {
    // The same committed-authorization rule the service applies; the service
    // re-checks it authoritatively before it starts anything.
    return ControlResult::Error(
        "unsupported",
        "a different uBlock Origin installation is present; uninstall it "
        "first");
  }

  content::WebContents* prompt_host = FindPromptHost(profile);
  if (!prompt_host) {
    return ControlResult::Error(
        "unsupported",
        "installing requires an open tab in this profile: Chromium's "
        "permission prompt is hosted by a tab");
  }
  ::ahoi::extensions::UboService* service =
      ::ahoi::extensions::UboServiceFactory::GetForProfile(profile);
  if (!service) {
    return ControlResult::Error(
        "unsupported",
        "the uBlock Origin service is not available for this profile");
  }
  if (IsServiceBusy(service->status())) {
    return ControlResult::Error(
        "job_failed", "another uBlock Origin operation is already running");
  }

  // The single product path: pinned Official GitHub release, download through
  // the browser's own loader, complete-CRX SHA-256, CRX3 proof, fixed ID and
  // manifest version, Chromium's permission prompt (skipped only for an
  // opted-in silent call), atomic authorization commit. The handler only starts
  // it.
  service->BeginPinnedBootstrapInstall(prompt_host,
                                       /*wait_for_install_dialog_close=*/false,
                                       silent);
  const ::ahoi::extensions::UboServiceStatus status = service->status();
  if (status.error != ::ahoi::extensions::UboServiceError::kNone) {
    return ServiceErrorResult(status.error);
  }
  base::DictValue result = PinnedInstallResult(ReadClassicState(profile),
                                               ServiceStateName(status.state));
  result.Set("silent", silent);
  return ControlResult::Success(std::move(result));
}

}  // namespace

ControlResult List(Profile* profile) {
  DCHECK(content::BrowserThread::CurrentlyOn(content::BrowserThread::UI));
  if (!IsSupportedProfile(profile)) {
    return UnsupportedProfile();
  }
  ::extensions::ExtensionRegistry* registry =
      ::extensions::ExtensionRegistry::Get(profile);
  if (!registry) {
    return ExtensionSystemUnavailable();
  }

  std::vector<std::pair<std::string, base::DictValue>> rows;
  for (const auto& extension : registry->GenerateInstalledExtensionsSet()) {
    if (!extension) {
      continue;
    }
    base::DictValue row;
    row.Set("id", extension->id());
    row.Set("name", extension->name());
    row.Set("version", extension->version().GetString());
    row.Set("enabled",
            registry->enabled_extensions().Contains(extension->id()));
    row.Set("source", std::string(SourceName(profile, *extension)));
    row.Set("location", std::string(LocationName(extension->location())));
    rows.emplace_back(extension->id(), std::move(row));
  }
  // A stable order keeps agent output and contract tests comparable; the
  // registry's own sets are hash-ordered.
  std::sort(rows.begin(), rows.end(),
            [](const auto& lhs, const auto& rhs) {
              return lhs.first < rhs.first;
            });

  base::ListValue extensions;
  for (auto& row : rows) {
    extensions.Append(std::move(row.second));
  }
  return ControlResult::Success(
      base::DictValue().Set("extensions", std::move(extensions)));
}

ControlResult SetEnabled(Profile* profile, const ControlParams& params) {
  DCHECK(content::BrowserThread::CurrentlyOn(content::BrowserThread::UI));
  const std::string* id = ReadExtensionId(params);
  const std::optional<bool> enabled = params.FindBool("enabled");
  if (!id) {
    return ControlResult::Error(
        "invalid_params", "extensionId must be a non-empty extension ID");
  }
  if (!enabled) {
    return ControlResult::Error("invalid_params",
                                "enabled must be a boolean");
  }
  if (!IsSupportedProfile(profile)) {
    return UnsupportedProfile();
  }

  ::extensions::ExtensionRegistry* registry =
      ::extensions::ExtensionRegistry::Get(profile);
  if (!registry) {
    return ExtensionSystemUnavailable();
  }
  const ::extensions::Extension* extension =
      registry->GetInstalledExtension(*id);
  if (!extension) {
    return ControlResult::Error("not_found",
                                "no such extension in this profile");
  }
  if (IsComponentLocation(extension->location())) {
    return ControlResult::Error(
        "unsupported", "component extensions are part of the browser");
  }

  ::extensions::ExtensionRegistrar* registrar =
      ::extensions::ExtensionRegistrar::Get(profile);
  ::extensions::ManagementPolicy* policy = ManagementPolicyFor(profile);
  if (!registrar || !policy) {
    return ExtensionSystemUnavailable();
  }

  // The policy error text is deliberately not forwarded: it is localized and
  // adds no information the caller can act on.
  std::u16string policy_error;
  if (!policy->UserMayModifySettings(extension, &policy_error)) {
    return ControlResult::Error("unsupported",
                                "the extension is managed by policy");
  }
  if (*enabled && policy->MustRemainDisabled(extension, nullptr)) {
    return ControlResult::Error("unsupported",
                                "policy keeps this extension disabled");
  }
  if (!*enabled && policy->MustRemainEnabled(extension, &policy_error)) {
    return ControlResult::Error("unsupported",
                                "policy keeps this extension enabled");
  }
  if (registry->blocklisted_extensions().Contains(*id)) {
    return ControlResult::Error("unsupported",
                                "the extension is blocklisted");
  }

  const bool is_enabled = registry->enabled_extensions().Contains(*id);
  if (is_enabled == *enabled) {
    base::DictValue result;
    result.Set("extensionId", *id);
    result.Set("enabled", *enabled);
    result.Set("changed", false);
    return ControlResult::Success(std::move(result));
  }

  if (*enabled) {
    ::extensions::ExtensionPrefs* prefs =
        ::extensions::ExtensionPrefs::Get(profile);
    if (!prefs) {
      return ExtensionSystemUnavailable();
    }
    // Enabling past a permission increase (or any other non-user disable) needs
    // Chromium's own enable prompt. The control surface never grants extension
    // permissions silently.
    for (auto reason : prefs->GetDisableReasons(*id)) {
      if (reason != ::extensions::disable_reason::DISABLE_USER_ACTION) {
        return ControlResult::Error(
            "unsupported",
            "enabling this extension requires Chromium's permission prompt");
      }
    }
  }

  // The settings UI announces the user's intent before mutating, and Ahoi's
  // native extension setup publishes that intent to sync. Skipping it here
  // would create the second truth the design forbids.
  if (!registrar->NotifyUserSettingsRequested(*extension, /*installed=*/true,
                                              *enabled)) {
    return ControlResult::Error("job_failed",
                                "the profile is shutting down");
  }
  if (*enabled) {
    registrar->EnableExtension(*id);
  } else {
    registrar->DisableExtension(
        *id, {::extensions::disable_reason::DISABLE_USER_ACTION});
  }

  if (registry->enabled_extensions().Contains(*id) != *enabled) {
    return ControlResult::Error("job_failed",
                                "the extension state did not change");
  }
  base::DictValue result;
  result.Set("extensionId", *id);
  result.Set("enabled", *enabled);
  result.Set("changed", true);
  return ControlResult::Success(std::move(result));
}

ControlResult Install(Profile* profile, const ControlParams& params) {
  DCHECK(content::BrowserThread::CurrentlyOn(content::BrowserThread::UI));
  const std::string* source = params.FindString("source");
  if (!source) {
    return ControlResult::Error(
        "invalid_params",
        "source must be \"verified_ubo_classic\" or \"store\"");
  }
  if (!IsSupportedProfile(profile)) {
    return UnsupportedProfile();
  }

  if (*source == kSourceStore) {
    if (!ReadExtensionId(params)) {
      return ControlResult::Error(
          "invalid_params", "extensionId is required for source \"store\"");
    }
    // Without the user's settings opt-in and confirm:true a Web Store install
    // stays Chromium's interactive flow; InstallDeferred() owns the silent one.
    return ControlResult::Error(
        "unsupported",
        "Web Store installs need Chromium's interactive prompt unless "
        "\"Install extensions without a prompt\" is allowed in settings and "
        "the call passes confirm:true");
  }
  if (*source != kSourceVerifiedUboClassic) {
    return ControlResult::Error(
        "invalid_params",
        "source must be \"verified_ubo_classic\" or \"store\"");
  }

  return InstallUboClassic(profile, /*silent=*/false);
}

void InstallDeferred(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done) {
  DCHECK(content::BrowserThread::CurrentlyOn(content::BrowserThread::UI));
  const std::string* source = params.FindString("source");
  const bool confirmed = params.FindBool("confirm").value_or(false);
  const bool allowed = IsSupportedProfile(profile) &&
                       IsSilentExtensionInstallAllowed(*profile->GetPrefs());
  if (!source || !confirmed || !allowed) {
    // Every unconfirmed or not opted-in call keeps the prompting behavior.
    std::move(done).Run(Install(profile, params));
    return;
  }
  if (*source == kSourceVerifiedUboClassic) {
    std::move(done).Run(InstallUboClassic(profile, /*silent=*/true));
    return;
  }
  if (*source != kSourceStore) {
    std::move(done).Run(Install(profile, params));
    return;
  }
  const std::string* id = ReadExtensionId(params);
  if (!id) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "extensionId is required for source \"store\""));
    return;
  }
  ::extensions::ExtensionRegistry* registry =
      ::extensions::ExtensionRegistry::Get(profile);
  if (!registry) {
    std::move(done).Run(ExtensionSystemUnavailable());
    return;
  }
  if (const ::extensions::Extension* existing =
          registry->GetInstalledExtension(*id)) {
    base::DictValue result;
    result.Set("extensionId", *id);
    result.Set("source", std::string(kSourceStore));
    result.Set("installed", true);
    result.Set("requiresRestart", false);
    result.Set("state", "installed");
    result.Set("name", existing->name());
    result.Set("version", existing->VersionString());
    result.Set("silent", true);
    std::move(done).Run(ControlResult::Success(std::move(result)));
    return;
  }
  ::ahoi::extensions::InstallWebstoreExtensionSilently(
      profile, *id,
      base::BindOnce(
          [](DeferredCompletion done,
             base::expected<::ahoi::extensions::WebstoreSilentInstallResult,
                            ::ahoi::extensions::WebstoreSilentInstallError>
                 outcome) {
            using ::ahoi::extensions::WebstoreSilentInstallError;
            if (!outcome.has_value()) {
              switch (outcome.error()) {
                case WebstoreSilentInstallError::kInvalidId:
                  std::move(done).Run(ControlResult::Error(
                      "invalid_params", "extensionId is not a valid ID"));
                  return;
                case WebstoreSilentInstallError::kProfileUnavailable:
                  std::move(done).Run(UnsupportedProfile());
                  return;
                case WebstoreSilentInstallError::kDownloadFailed:
                  std::move(done).Run(ControlResult::Error(
                      "job_failed",
                      "the Web Store did not deliver a package for this ID"));
                  return;
                case WebstoreSilentInstallError::kBlocklisted:
                  std::move(done).Run(ControlResult::Error(
                      "job_failed",
                      "Chromium blocklisted this extension; it stays disabled"));
                  return;
                case WebstoreSilentInstallError::kInstallFailed:
                  std::move(done).Run(ControlResult::Error(
                      "job_failed",
                      "Chromium refused the package (publisher proof, ID or "
                      "requirements)"));
                  return;
              }
            }
            base::DictValue result;
            result.Set("extensionId", outcome->extension_id);
            result.Set("source", std::string(kSourceStore));
            result.Set("installed", true);
            result.Set("requiresRestart", false);
            result.Set("state", "installed");
            result.Set("name", outcome->name);
            result.Set("version", outcome->version);
            result.Set("enabled", outcome->enabled);
            result.Set("silent", true);
            std::move(done).Run(ControlResult::Success(std::move(result)));
          },
          std::move(done)));
}

ControlResult Uninstall(Profile* profile, const ControlParams& params) {
  DCHECK(content::BrowserThread::CurrentlyOn(content::BrowserThread::UI));
  const std::string* id = ReadExtensionId(params);
  const std::optional<bool> confirm = params.FindBool("confirm");
  if (!id) {
    return ControlResult::Error(
        "invalid_params", "extensionId must be a non-empty extension ID");
  }
  if (!confirm || !*confirm) {
    return ControlResult::Error("invalid_params",
                                "uninstall requires confirm: true");
  }
  if (!IsSupportedProfile(profile)) {
    return UnsupportedProfile();
  }

  ::extensions::ExtensionRegistry* registry =
      ::extensions::ExtensionRegistry::Get(profile);
  if (!registry) {
    return ExtensionSystemUnavailable();
  }
  const ::extensions::Extension* extension =
      registry->GetInstalledExtension(*id);
  if (!extension) {
    return ControlResult::Error("not_found",
                                "no such extension in this profile");
  }
  if (IsComponentLocation(extension->location())) {
    return ControlResult::Error(
        "unsupported", "component extensions are part of the browser");
  }

  ::extensions::ExtensionRegistrar* registrar =
      ::extensions::ExtensionRegistrar::Get(profile);
  ::extensions::ManagementPolicy* policy = ManagementPolicyFor(profile);
  if (!registrar || !policy) {
    return ExtensionSystemUnavailable();
  }

  std::u16string policy_error;
  if (!policy->UserMayModifySettings(extension, &policy_error) ||
      policy->MustRemainInstalled(extension, &policy_error)) {
    return ControlResult::Error("unsupported",
                                "the extension is managed by policy");
  }

  // USER_INITIATED is the user's own removal: it clears Ahoi's uBO
  // authorization through the product's registry observer and reports the
  // intent to the native extension setup. The error text stays local.
  std::u16string uninstall_error;
  if (!registrar->UninstallExtension(
          *id, ::extensions::UNINSTALL_REASON_USER_INITIATED,
          &uninstall_error)) {
    return ControlResult::Error("job_failed",
                                "the extension could not be uninstalled");
  }
  // The registry drops the extension synchronously; file and site-data cleanup
  // continues in the background.
  if (registry->GetInstalledExtension(*id)) {
    return ControlResult::Error(
        "job_failed",
        "the extension is still installed after the uninstall request");
  }
  base::DictValue result;
  result.Set("extensionId", *id);
  result.Set("uninstalled", true);
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control
