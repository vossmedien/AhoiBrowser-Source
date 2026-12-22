// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/profile_sync_ui_bridge.h"

#include <utility>

#include "net/base/url_util.h"

namespace ahoi::sync {

bool IsRemoteDownloadDestinationAllowed(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() &&
         !url.has_username() && !url.has_password() && !url.host().empty() &&
         !url.HostIsIPAddress() && !net::IsLocalhost(url) &&
         !net::IsHostnameNonUnique(url.host());
}

NativeExtensionSetupSnapshot ProfileSyncUiBridge::ReadNativeExtensionSetup() {
  return {};
}

void ProfileSyncUiBridge::ApplyNativeExtensionSetup(
    ExtensionRestoreRequest request,
    base::OnceCallback<void(ExtensionRestoreResult)> completion) {
  std::move(completion)
      .Run({.operation_id = request.operation_id,
            .revision = std::move(request.revision),
            .disposition = ExtensionRestoreDisposition::kUnsupported});
}

SharedTabNativeSupport ProfileSyncUiBridge::GetSharedTabNativeSupport() const {
  return {};
}

bool ProfileSyncUiBridge::ExportTabTreeSyncSnapshot(
    tab_tree::TabTreeSnapshot* snapshot,
    std::string* baseline_receipt) {
  return false;
}

void ProfileSyncUiBridge::ApplySyncedTabTreeSnapshotWithReceipt(
    tab_tree::TabTreeSnapshot snapshot,
    std::string baseline_receipt,
    base::RepeatingCallback<bool()> authorization,
    base::OnceCallback<void(tab_tree::TabTreeStore::Result)> completion) {
  std::move(completion).Run(tab_tree::TabTreeStore::Result::kInvalidArgument);
}

void ProfileSyncUiBridge::ConfirmRemoteDownloadFromCommand(
    const GURL& url,
    base::RepeatingCallback<bool()> authorization,
    base::OnceCallback<void(bool)> completion) {
  std::move(completion).Run(false);
}

}  // namespace ahoi::sync
