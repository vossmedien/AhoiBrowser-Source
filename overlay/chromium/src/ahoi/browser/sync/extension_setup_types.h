// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_EXTENSION_SETUP_TYPES_H_
#define AHOI_BROWSER_SYNC_EXTENSION_SETUP_TYPES_H_

#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/sync/sync_authorization.h"
#include "base/uuid.h"

namespace ahoi::sync {

// Source is code-owned routing, NEVER a URL, package bytes, signing key or a
// claim that a peer already granted this profile's extension permissions.
enum class ExtensionInstallSource {
  kChromeWebStore = 0,
  kPinnedUblockClassic = 1
};

// The three uBO identities this layer must tell apart. They are duplicated from
// ahoi/browser/extensions/ubo_product_config.h on purpose: this UI-free target
// must not depend on the extension layer. The repository contract test
// tests/repository/test_extension_install_contract.py fails when the copies
// drift apart.
inline constexpr char kUboClassicExtensionId[] =
    "fkgkibajhfbepljeaefdnfnegdcjomkh";
inline constexpr char kUboFormerClassicWebStoreExtensionId[] =
    "cjpalhdlnbpafiamejdnhcphjbkeiagm";
inline constexpr char kUboLiteExtensionId[] =
    "ddkjiahejlhfcafbddmgiahcphecmpfh";

struct ExtensionDesiredConfiguration {
  std::string extension_id;
  ExtensionInstallSource source = ExtensionInstallSource::kChromeWebStore;
  bool installed = true;
  bool enabled = true;

  friend bool operator==(const ExtensionDesiredConfiguration&,
                         const ExtensionDesiredConfiguration&) = default;
};

// Partial/loading capture is not uninstall intent. Native should include all
// eligible regular-profile extensions, excluding unpacked, component, policy
// and externally installed packages whose trusted restore route is unknown.
struct NativeExtensionSetupSnapshot {
  bool complete = false;
  // ALL actually installed profile IDs, including non-restorable entries.
  // Local readback only: absence from the eligible subset below cannot prove
  // successful uninstall of an extension that became policy-managed meanwhile.
  std::vector<std::string> installed_extension_ids;
  std::vector<ExtensionDesiredConfiguration> extensions;
};

enum class ExtensionRestoreDisposition {
  kApplied,
  kNeedsConfirmation,
  kPending,
  kBlockedByPolicy,
  kUnsupported,
  kFailed,
  kCancelled,
};

struct ExtensionRestoreRequest {
  ExtensionDesiredConfiguration desired;
  base::Uuid operation_id;
  // Opaque binding to the exact intended shared version. Preserve through
  // native callbacks; it is not a file path or a second native storage ID.
  std::string revision;
  // True only for an explicit local Retry/Install action. Passive sync must
  // not steal focus to raise a permission prompt; report NeedsConfirmation.
  bool user_initiated = false;
  SyncAuthorization authorization;
};

struct ExtensionRestoreResult {
  base::Uuid operation_id;
  std::string revision;
  ExtensionRestoreDisposition disposition =
      ExtensionRestoreDisposition::kUnsupported;
};

bool IsValidExtensionDesiredConfiguration(
    const ExtensionDesiredConfiguration& desired);

// A synced desire for uBlock Origin Lite is at most the Classic wish: the
// product installs the pinned Classic release, never Lite, and Lite is never
// silently removed. Returns the pinned-Classic desired configuration for a Lite
// desire (keeping installed/enabled), otherwise nullopt.
std::optional<ExtensionDesiredConfiguration> ClassicWishFromUboLiteDesire(
    const ExtensionDesiredConfiguration& desired);

// The single routing decision for a wish that is about to be restored:
// - a synced Lite wish is the pinned Classic wish (ClassicWishFromUboLiteDesire),
// - every other wish survives only when it is valid on its own.
// DecodeExtensionSetupSetting applies this before a synced record can reach the
// native operation, and the native operation applies it again so a Lite wish can
// never bypass the mapping on a direct call path. Returns nullopt for a wish
// that must not be restored at all.
std::optional<ExtensionDesiredConfiguration> ResolveExtensionRestoreWish(
    const ExtensionDesiredConfiguration& desired);


}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_EXTENSION_SETUP_TYPES_H_
