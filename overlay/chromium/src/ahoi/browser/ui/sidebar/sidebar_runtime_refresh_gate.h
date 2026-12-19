// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_REFRESH_GATE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_REFRESH_GATE_H_

#include <utility>

#include "base/time/time.h"

namespace ahoi::sidebar {

// Coalesces high-frequency tab metadata notifications (title, favicon, loading
// spinner) into a single runtime-presentation pass without delaying structural
// tab-strip mutations.
inline constexpr base::TimeDelta kTabMetadataRefreshCoalesceDelay =
    base::Milliseconds(70);

// Coalesces asynchronous runtime-presentation refreshes without allowing them
// to replace the Views source of an active native AppKit drag session.
class SidebarRuntimeRefreshGate {
 public:
  enum class ScheduleAction {
    kNone = 0,
    kPostImmediate,
    kStartCoalescedTimer,
  };

  ScheduleAction RequestImmediate(bool drag_active,
                                  bool structure_dirty = true) {
    structure_dirty_ |= structure_dirty;
    if (drag_active) {
      deferred_during_drag_ = true;
      return ScheduleAction::kNone;
    }
    if (scheduled_) {
      return ScheduleAction::kNone;
    }
    coalesced_scheduled_ = false;
    scheduled_ = true;
    return ScheduleAction::kPostImmediate;
  }

  ScheduleAction RequestCoalesced(bool drag_active) {
    if (drag_active) {
      deferred_during_drag_ = true;
      return ScheduleAction::kNone;
    }
    if (scheduled_ || coalesced_scheduled_) {
      return ScheduleAction::kNone;
    }
    coalesced_scheduled_ = true;
    return ScheduleAction::kStartCoalescedTimer;
  }

  bool TrySchedule(bool drag_active) {
    return RequestImmediate(drag_active) == ScheduleAction::kPostImmediate;
  }

  // Called by the posted refresh task or direct refresh. Returns false when
  // the refresh must defer because a drag began after it was scheduled.
  bool BeginRefresh(bool drag_active, bool* structure_dirty = nullptr) {
    scheduled_ = false;
    coalesced_scheduled_ = false;
    if (drag_active) {
      deferred_during_drag_ = true;
      return false;
    }
    deferred_during_drag_ = false;
    const bool dirty = std::exchange(structure_dirty_, false);
    if (structure_dirty) {
      *structure_dirty = dirty;
    }
    return true;
  }

  // Consumes one deferred refresh after the final drag source is released.
  bool ConsumeDeferredAfterDrag(bool drag_active) {
    if (drag_active || !deferred_during_drag_) {
      return false;
    }
    deferred_during_drag_ = false;
    return true;
  }

  bool scheduled_for_testing() const { return scheduled_; }
  bool coalesced_for_testing() const { return coalesced_scheduled_; }
  bool deferred_for_testing() const { return deferred_during_drag_; }
  bool structure_dirty_for_testing() const { return structure_dirty_; }

 private:
  bool scheduled_ = false;
  bool coalesced_scheduled_ = false;
  bool deferred_during_drag_ = false;
  bool structure_dirty_ = false;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_REFRESH_GATE_H_
