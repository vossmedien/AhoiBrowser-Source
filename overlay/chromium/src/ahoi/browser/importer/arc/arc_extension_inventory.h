// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_INVENTORY_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_INVENTORY_H_

#include <string>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_types.h"

namespace ahoi::importer::arc {

enum class ArcExtensionRoute { kWebStore, kPinnedClassic, kUnsupported };
enum class ArcExtensionInventoryStatus {
  kOk,
  kUnavailable,
  kSourceInUse,
  kInvalidMetadata,
};

// Detached metadata only. No source path, permissions grant, settings, package
// bytes or account data crosses into the Settings page.
struct ArcExtensionEntry {
  std::string id;
  std::string name;
  std::string version;
  std::vector<std::string> profiles;
  ArcExtensionRoute route = ArcExtensionRoute::kUnsupported;
  std::string unavailable_reason;

  bool operator==(const ArcExtensionEntry&) const = default;
};

struct ArcExtensionInventory {
  ArcExtensionInventoryStatus status = ArcExtensionInventoryStatus::kUnavailable;
  std::vector<ArcExtensionEntry> entries;
  // Local source/target separation gate; never serialized to WebUI.
  base::FilePath source_root;
  // Local revalidation binding; never published, logged or persisted.
  std::string fingerprint;
};

// What an explicit install action for one inventory entry must do against the
// Ahoi profile's COMPLETE installed-ID list.
enum class ArcExtensionTargetAction {
  kAlreadyInstalled,
  kShowClassicDialog,
  kStoreInstall,
  kUnsupported,
};

// A Lite takeover entry is judged by the pinned Classic release it maps onto,
// never by the Lite package itself: with Classic installed it is already
// installed, without Classic it opens the verified Classic dialog. The Lite
// identity is never installed, enabled or removed by a takeover.
ArcExtensionTargetAction DecideArcExtensionTargetAction(
    const ArcExtensionEntry& entry,
    const std::vector<std::string>& installed_ids);

// True when a takeover entry must be shown as already installed. Same decision
// as DecideArcExtensionTargetAction, for the discovery payload.
bool ArcExtensionIsAlreadyInstalled(
    const ArcExtensionEntry& entry,
    const std::vector<std::string>& installed_ids);

// Blocking, read-only and bounded. Production discovery authenticates Arc and
// requires its processes/source handles to be closed before and after reading.
ArcExtensionInventory DiscoverArcExtensionInventory(
    const std::vector<std::string>& selected_profiles);

// The same reader on already discovered source paths; also the fixture seam.
// Preferences/Secure Preferences are read only for registered extension
// metadata, never backed up or passed to the ordinary import transaction.
ArcExtensionInventory ReadArcExtensionInventory(
    const ArcSource& source,
    const std::vector<std::string>& selected_profiles);

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_INVENTORY_H_
