// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_NAVIGATION_SETTING_VALUES_H_
#define AHOI_BROWSER_SYNC_NAVIGATION_SETTING_VALUES_H_

#include <cstddef>

#include "base/values.h"

namespace ahoi::sync {

// Link routing (V4.3, #23). Equal to navigation::kLinkRoutingPref; the value
// is the unchanged routing format version 1 written by
// navigation::WriteRoutingSettings. Targets are logical Workspace UUIDs.
inline constexpr char kLinkRoutingSettingId[] = "ahoi.navigation.link_routing";
// Custom keyboard shortcuts (V4.3, #23). Equal to
// shortcuts::kShortcutBindingsPref: command id -> serialized accelerators.
inline constexpr char kShortcutBindingsSettingId[] = "ahoi.shortcuts.bindings";

// Defensive shape bounds only. The binding limit is the 8192-byte value_json
// cap of every PermittedSetting record (sync_merge.cc), roughly 40 rules
// without path prefixes; a larger value is not published (see
// docs/BROWSER_SETTINGS_SYNC.md).
inline constexpr size_t kMaxSyncedRoutingRules = 256;
inline constexpr size_t kMaxSyncedRoutingHostBytes = 1024;
inline constexpr size_t kMaxSyncedRoutingPathBytes = 4096;
inline constexpr size_t kMaxSyncedShortcutCommands = 128;
inline constexpr size_t kMaxSyncedShortcutCommandIdBytes = 64;
inline constexpr size_t kMaxSyncedAcceleratorsPerCommand = 4;

// Wire-shape checks shared with Swift's CompanionBrowserSettingCatalog. They
// accept exactly the canonical structure the native writers produce and keep
// this module free of navigation/UI dependencies. The native readers stay the
// final authority: navigation::ParseRoutingSettings drops a non-canonical
// host, shortcuts::ReadOverrides an unknown command or invalid key. Unknown
// command ids are accepted on purpose, so a newer Mac's command does not make
// the whole bindings value unsyncable for an older one.
bool ValidateLinkRoutingSettingValue(const base::Value& value);
bool ValidateShortcutBindingsSettingValue(const base::Value& value);

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_NAVIGATION_SETTING_VALUES_H_
