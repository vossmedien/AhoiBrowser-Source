// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_
#define AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_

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

using WebstoreSilentInstallCallback = base::OnceCallback<void(
    base::expected<WebstoreSilentInstallResult, WebstoreSilentInstallError>)>;

// Installs one Chrome Web Store extension by ID without Chromium's permission
// prompt. Only the control surface calls this, after its admin scope,
// `confirm:true` and the user's settings opt-in.
//
// The package comes from Chromium's own Web Store update endpoint and must carry
// the Web Store publisher proof (CRX3_WITH_PUBLISHER_PROOF) and the requested
// ID; anything else is refused by CrxInstaller. A blocklisted id is refused
// before the package reaches CrxInstaller and reported as an error. The
// transaction owns itself, ends with the profile and always answers `callback`
// exactly once on the UI sequence.
void InstallWebstoreExtensionSilently(Profile* profile,
                                      const std::string& extension_id,
                                      WebstoreSilentInstallCallback callback);

}  // namespace ahoi::extensions

#endif  // AHOI_BROWSER_EXTENSIONS_WEBSTORE_SILENT_INSTALLER_H_
