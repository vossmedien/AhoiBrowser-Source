// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_
#define AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/types/expected.h"

class Profile;

namespace ahoi::extensions {

enum class WebstoreSilentInstallError {
  kInvalidId,
  kProfileUnavailable,
  kDownloadFailed,
  kInstallFailed,
  kBlocklisted,
};

struct WebstoreSilentInstallResult {
  std::string extension_id;
  std::string name;
  std::string version;
  bool enabled = false;
};

struct WebstoreSilentInstallOptions {
  WebstoreSilentInstallOptions();
  WebstoreSilentInstallOptions(const WebstoreSilentInstallOptions&);
  WebstoreSilentInstallOptions& operator=(const WebstoreSilentInstallOptions&);
  WebstoreSilentInstallOptions(WebstoreSilentInstallOptions&&);
  WebstoreSilentInstallOptions& operator=(WebstoreSilentInstallOptions&&);
  ~WebstoreSilentInstallOptions();

  // Optional operation-scoped authorization lease. When set, it is checked
  // before download, before unpacking, and forwarded to CrxInstaller.
  base::RepeatingCallback<bool()> activation_authorization;
  // When true, register the extension disabled without briefly activating it.
  bool install_disabled = false;
};

// Destroying the handle cancels an in-flight download/install and suppresses
// any pending callback.
class WebstoreSilentInstallHandle {
 public:
  virtual ~WebstoreSilentInstallHandle() = default;
};

using WebstoreSilentInstallCallback = base::OnceCallback<void(
    base::expected<WebstoreSilentInstallResult, WebstoreSilentInstallError>)>;

// Installs one Chrome Web Store extension by ID without Chromium's permission
// prompt. Used by the control surface (with admin scope, confirm:true and the
// local settings opt-in) and by background extension-setup sync restoration
// (ADR 0010, user decision 2026-12-16, with an operation-bound lease).
//
// The package comes from Chromium's own Web Store update endpoint and must carry
// the Web Store publisher proof (CRX3_WITH_PUBLISHER_PROOF) and the requested
// ID; anything else is refused by CrxInstaller. A blocklisted id is refused
// before the package reaches CrxInstaller and reported as an error.
std::unique_ptr<WebstoreSilentInstallHandle> StartWebstoreSilentInstall(
    Profile* profile,
    const std::string& extension_id,
    WebstoreSilentInstallOptions options,
    WebstoreSilentInstallCallback callback);

// Fire-and-forget wrapper for the control surface. The transaction owns itself,
// ends with the profile and always answers `callback` exactly once on the UI
// sequence.
void InstallWebstoreExtensionSilently(Profile* profile,
                                      const std::string& extension_id,
                                      WebstoreSilentInstallCallback callback);

}  // namespace ahoi::extensions

#endif  // AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_
