// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/extension_setup_types.h"

#include <algorithm>

namespace ahoi::sync {
namespace {

// A well-formed wish: 32 identity characters and the installed/enabled
// invariant. Source routing and the uBO identity rules stay in
// IsValidExtensionDesiredConfiguration.
bool HasValidWishShape(const ExtensionDesiredConfiguration& desired) {
  return desired.extension_id.size() == 32 &&
         std::ranges::all_of(desired.extension_id,
                             [](char c) { return c >= 'a' && c <= 'p'; }) &&
         (desired.installed || !desired.enabled);
}

}  // namespace

bool IsValidExtensionDesiredConfiguration(
    const ExtensionDesiredConfiguration& desired) {
  if (!HasValidWishShape(desired)) {
    return false;
  }
  switch (desired.source) {
    case ExtensionInstallSource::kChromeWebStore:
      // The pinned Classic release has a different actual publisher identity;
      // it must never be fetched as an arbitrary/obsolete store package.
      // Lite is excluded as well: the product wants the pinned Classic release
      // and maps a synced Lite wish onto that wish (ClassicWishFromUboLiteDesire)
      // instead of installing Lite through the generic store route.
      return desired.extension_id != kUboClassicExtensionId &&
             desired.extension_id != kUboFormerClassicWebStoreExtensionId &&
             desired.extension_id != kUboLiteExtensionId;
    case ExtensionInstallSource::kPinnedUblockClassic:
      return desired.extension_id == kUboClassicExtensionId;
  }
  return false;
}

std::optional<ExtensionDesiredConfiguration> ClassicWishFromUboLiteDesire(
    const ExtensionDesiredConfiguration& desired) {
  // The incoming Lite wish is judged by shape only: the store-route rules
  // deliberately reject Lite, and the produced Classic tuple is validated on
  // its own so a broken mapping can never leave this function.
  if (desired.extension_id != kUboLiteExtensionId ||
      desired.source != ExtensionInstallSource::kChromeWebStore ||
      !HasValidWishShape(desired)) {
    return std::nullopt;
  }
  ExtensionDesiredConfiguration classic{
      .extension_id = kUboClassicExtensionId,
      .source = ExtensionInstallSource::kPinnedUblockClassic,
      .installed = desired.installed,
      .enabled = desired.enabled,
  };
  if (!IsValidExtensionDesiredConfiguration(classic)) {
    return std::nullopt;
  }
  return classic;
}

std::optional<ExtensionDesiredConfiguration> ResolveExtensionRestoreWish(
    const ExtensionDesiredConfiguration& desired) {
  if (auto classic = ClassicWishFromUboLiteDesire(desired)) {
    return classic;
  }
  return IsValidExtensionDesiredConfiguration(desired)
             ? std::make_optional(desired)
             : std::nullopt;
}

}  // namespace ahoi::sync
