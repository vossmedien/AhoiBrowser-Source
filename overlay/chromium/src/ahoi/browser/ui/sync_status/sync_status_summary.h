// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_SUMMARY_H_
#define AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_SUMMARY_H_

#include <string>
#include <vector>

#include "ahoi/browser/sync/sync_model.h"
#include "ahoi/browser/sync/sync_status_presentation.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace ahoi::sync_status {

// The sentence Settings and the toolbar show for one sync state.
std::u16string StatusText(sync::SyncStatusReason reason);

enum class Tone {
  // Sync is off: the toolbar shows nothing.
  kOff,
  kReady,
  // Works by itself, nothing to do.
  kBusy,
  // Needs the user or keeps this Mac local.
  kAttention,
};

Tone ToneFor(sync::SyncStatusReason reason);

struct Device {
  sync::DeviceType type = sync::DeviceType::kOther;
  std::u16string name;
  bool is_this_device = false;
  bool online = false;
  base::Time last_seen;

  friend bool operator==(const Device&, const Device&) = default;
};

inline constexpr size_t kMaxDevices = 6;

// This device first, then the ones online, then by the time they were last
// seen. Devices that have been gone for longer than their tabs stay visible
// are left out.
std::vector<Device> DevicesToShow(const sync::DeviceTabsSnapshot& snapshot,
                                  const base::Uuid& local_device_id,
                                  base::Time now);

}  // namespace ahoi::sync_status

#endif  // AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_SUMMARY_H_
