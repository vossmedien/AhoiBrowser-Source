// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/extensions/webstore_silent_installer.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/escape.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/crx_file/id_util.h"
#include "components/version_info/version_info.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/blocklist.h"
#include "extensions/browser/blocklist_state.h"
#include "extensions/browser/crx_file_info.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/browser/install/crx_install_error.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_urls.h"
#include "extensions/common/verifier_formats.h"
#include "net/base/load_flags.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace ahoi::extensions {
namespace {

// Chrome Web Store packages are far below this; the cap bounds disk use when the
// endpoint misbehaves.
constexpr int64_t kMaximumPackageBytes = 256 * 1024 * 1024;
constexpr base::TimeDelta kDownloadTimeout = base::Minutes(5);

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("ahoi_control_webstore_install", R"(
      semantics {
        sender: "AhoiBrowser local control surface"
        description:
          "Downloads one Chrome Web Store extension package that a local "
          "control client asked to install after the user allowed installs "
          "without a prompt in settings."
        trigger:
          "A control client with the admin scope calls extension.install with "
          "source \"store\", an extension ID and confirm:true."
        data: "The extension ID and the browser version."
        destination: GOOGLE_OWNED_SERVICE
        internal { contacts { email: "security@ahoibrowser.app" } }
        user_data { type: NONE }
        last_reviewed: "2026-10-30"
      }
      policy {
        cookies_allowed: NO
        setting:
          "Settings > AhoiBrowser > Local control > Install extensions without "
          "a prompt (off by default)."
        policy_exception_justification: "Not implemented."
      })");

// Chromium's own Web Store update endpoint, the same one the extension updater
// uses; `response=redirect` answers with the package itself.
GURL PackageUrl(const std::string& extension_id) {
  const std::string x_value = base::EscapeQueryParamValue(
      base::JoinString({"id=" + extension_id, "installsource=ondemand", "uc"},
                       "&"),
      /*use_plus=*/true);
  const std::string query =
      "response=redirect&acceptformat=crx3&prodversion=" +
      std::string(version_info::GetVersionNumber()) + "&x=" + x_value;
  GURL::Replacements replacements;
  replacements.SetQueryStr(query);
  return ::extension_urls::GetWebstoreUpdateUrl().ReplaceComponents(
      replacements);
}

void DeleteFileOffThread(base::FilePath path) {
  if (path.empty()) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(base::IgnoreResult(&base::DeleteFile), std::move(path)));
}

class WebstoreSilentInstall final : public ProfileObserver {
 public:
  WebstoreSilentInstall(Profile* profile,
                        std::string extension_id,
                        WebstoreSilentInstallOptions options,
                        WebstoreSilentInstallCallback callback)
      : profile_(profile),
        extension_id_(std::move(extension_id)),
        options_(std::move(options)),
        callback_(std::move(callback)) {
    profile_observation_.Observe(profile_);
  }

  ~WebstoreSilentInstall() override = default;

  base::WeakPtr<WebstoreSilentInstall> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  void Cancel() {
    callback_.Reset();
    TeardownAndDelete();
  }

  void Start() {
    if (!IsAuthorized()) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = PackageUrl(extension_id_);
    request->method = "GET";
    request->load_flags = net::LOAD_DISABLE_CACHE;
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    loader_ =
        network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
    loader_->SetTimeoutDuration(kDownloadTimeout);
    loader_->DownloadToTempFile(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess()
            .get(),
        base::BindOnce(&WebstoreSilentInstall::OnDownloaded,
                       weak_factory_.GetWeakPtr()),
        kMaximumPackageBytes);
  }

  void OnProfileWillBeDestroyed(Profile*) override {
    Finish(base::unexpected(WebstoreSilentInstallError::kProfileUnavailable));
  }

 private:
  bool IsAuthorized() const {
    return !options_.activation_authorization ||
           options_.activation_authorization.Run();
  }

  void OnDownloaded(base::FilePath path) {
    package_path_ = std::move(path);
    const network::mojom::URLResponseHead* head =
        loader_ ? loader_->ResponseInfo() : nullptr;
    const int status =
        head && head->headers ? head->headers->response_code() : 0;
    loader_.reset();
    if (!IsAuthorized()) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    if (package_path_.empty() || status != 200) {
      Finish(base::unexpected(WebstoreSilentInstallError::kDownloadFailed));
      return;
    }

    // A silent CrxInstaller no longer refuses a blocklisted package: it
    // installs it with kInstallFlagIsBlocklistedForMalware and leaves
    // quarantining to the extension service. Ask the blocklist first so a
    // blocklisted id never reaches the profile.
    ::extensions::Blocklist* blocklist =
        ::extensions::ExtensionsBrowserClient::Get()->GetBlocklist(profile_);
    if (!blocklist) {
      // Without a blocklist answer the package must not be unpacked.
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    blocklist->IsBlocklisted(
        extension_id_,
        base::BindOnce(&WebstoreSilentInstall::OnBlocklistState,
                       weak_factory_.GetWeakPtr()));
  }

  void OnBlocklistState(::extensions::BlocklistState state) {
    if (!IsAuthorized()) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    // BLOCKLISTED_UNKNOWN means the server gave no state for an id Safe
    // Browsing already flagged; a silent install would trust it anyway.
    if (state != ::extensions::NOT_BLOCKLISTED) {
      Finish(base::unexpected(WebstoreSilentInstallError::kBlocklisted));
      return;
    }

    // The default off-store reason keeps the Web Store rule: CrxInstaller only
    // accepts a package signed with the Web Store publisher proof whose key
    // yields exactly the requested ID.
    installer_ = ::extensions::CrxInstaller::CreateSilent(profile_);
    installer_->set_expected_id(extension_id_);
    installer_->set_allow_silent_install(true);
    installer_->set_is_gallery_install(true);
    installer_->set_install_immediately(true);
    // The settings opt-in is device-local ("nur auf diesem Mac"); without this
    // the silent install would sync to the user's other machines, where no one
    // agreed to it.
    installer_->set_do_not_sync(true);
    installer_->set_delete_source(false);
    if (options_.activation_authorization) {
      installer_->set_activation_authorization(
          options_.activation_authorization);
    }
    if (options_.install_disabled) {
      installer_->set_install_disabled(true);
    }
    installer_->AddInstallerCallback(base::BindOnce(
        &WebstoreSilentInstall::OnInstalled, weak_factory_.GetWeakPtr()));

    ::extensions::CRXFileInfo file_info(
        package_path_, ::extensions::GetWebstoreVerifierFormat(
                           /*test_publisher_enabled=*/false));
    file_info.extension_id = extension_id_;
    installer_->InstallCrxFile(file_info);
    // InstallCrxFile() leaves source_file() empty when it could not start; no
    // installer callback follows in that case.
    if (installer_ && installer_->source_file().empty()) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
    }
  }

  void OnInstalled(const std::optional<::extensions::CrxInstallError>& error) {
    if (!IsAuthorized() || error) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    auto* registry = ::extensions::ExtensionRegistry::Get(profile_);
    if (!registry) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    // A silent CrxInstaller installs a blocklisted package and lets the
    // extension service quarantine it; the caller must learn that instead of a
    // success.
    if (registry->blocklisted_extensions().Contains(extension_id_)) {
      Finish(base::unexpected(WebstoreSilentInstallError::kBlocklisted));
      return;
    }
    const ::extensions::Extension* extension =
        registry->GetInstalledExtension(extension_id_);
    if (!extension) {
      Finish(base::unexpected(WebstoreSilentInstallError::kInstallFailed));
      return;
    }
    WebstoreSilentInstallResult result;
    result.extension_id = extension_id_;
    result.name = extension->name();
    result.version = extension->VersionString();
    result.enabled = registry->enabled_extensions().Contains(extension_id_);
    Finish(std::move(result));
  }

  void TeardownAndDelete() {
    weak_factory_.InvalidateWeakPtrs();
    profile_observation_.Reset();
    loader_.reset();
    // Finish() can run inside CrxInstaller's own result callback; dropping the
    // last reference there would destroy it mid-call.
    if (installer_) {
      base::SequencedTaskRunner::GetCurrentDefault()->ReleaseSoon(
          FROM_HERE, std::move(installer_));
    }
    DeleteFileOffThread(std::move(package_path_));
    delete this;
  }

  // Answers once, releases the package and deletes the transaction.
  void Finish(base::expected<WebstoreSilentInstallResult,
                             WebstoreSilentInstallError> result) {
    WebstoreSilentInstallCallback callback = std::move(callback_);
    TeardownAndDelete();
    if (callback) {
      std::move(callback).Run(std::move(result));
    }
  }

  raw_ptr<Profile> profile_;
  const std::string extension_id_;
  WebstoreSilentInstallOptions options_;
  WebstoreSilentInstallCallback callback_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  scoped_refptr<::extensions::CrxInstaller> installer_;
  base::FilePath package_path_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<WebstoreSilentInstall> weak_factory_{this};
};

class ScopedHandle final : public WebstoreSilentInstallHandle {
 public:
  explicit ScopedHandle(base::WeakPtr<WebstoreSilentInstall> install)
      : install_(std::move(install)) {}
  ~ScopedHandle() override {
    if (install_) {
      install_->Cancel();
    }
  }

 private:
  base::WeakPtr<WebstoreSilentInstall> install_;
};

}  // namespace

WebstoreSilentInstallOptions::WebstoreSilentInstallOptions() = default;
WebstoreSilentInstallOptions::WebstoreSilentInstallOptions(
    const WebstoreSilentInstallOptions&) = default;
WebstoreSilentInstallOptions& WebstoreSilentInstallOptions::operator=(
    const WebstoreSilentInstallOptions&) = default;
WebstoreSilentInstallOptions::WebstoreSilentInstallOptions(
    WebstoreSilentInstallOptions&&) = default;
WebstoreSilentInstallOptions& WebstoreSilentInstallOptions::operator=(
    WebstoreSilentInstallOptions&&) = default;
WebstoreSilentInstallOptions::~WebstoreSilentInstallOptions() = default;

std::unique_ptr<WebstoreSilentInstallHandle> StartWebstoreSilentInstall(
    Profile* profile,
    const std::string& extension_id,
    WebstoreSilentInstallOptions options,
    WebstoreSilentInstallCallback callback) {
  if (!callback) {
    return nullptr;
  }
  if (!crx_file::id_util::IdIsValid(extension_id)) {
    std::move(callback).Run(
        base::unexpected(WebstoreSilentInstallError::kInvalidId));
    return nullptr;
  }
  if (!profile || profile->IsOffTheRecord() || !profile->IsRegularProfile()) {
    std::move(callback).Run(
        base::unexpected(WebstoreSilentInstallError::kProfileUnavailable));
    return nullptr;
  }
  if (options.activation_authorization &&
      !options.activation_authorization.Run()) {
    std::move(callback).Run(
        base::unexpected(WebstoreSilentInstallError::kInstallFailed));
    return nullptr;
  }
  // Owns itself until Finish() or handle-driven Cancel().
  auto* install = new WebstoreSilentInstall(
      profile, extension_id, std::move(options), std::move(callback));
  auto handle = std::make_unique<ScopedHandle>(install->GetWeakPtr());
  install->Start();
  return handle;
}

void InstallWebstoreExtensionSilently(Profile* profile,
                                      const std::string& extension_id,
                                      WebstoreSilentInstallCallback callback) {
  if (!callback) {
    return;
  }
  if (!crx_file::id_util::IdIsValid(extension_id)) {
    std::move(callback).Run(
        base::unexpected(WebstoreSilentInstallError::kInvalidId));
    return;
  }
  if (!profile || profile->IsOffTheRecord() || !profile->IsRegularProfile()) {
    std::move(callback).Run(
        base::unexpected(WebstoreSilentInstallError::kProfileUnavailable));
    return;
  }
  // Owns itself until Finish().
  (new WebstoreSilentInstall(profile, extension_id, {}, std::move(callback)))
      ->Start();
}

}  // namespace ahoi::extensions
