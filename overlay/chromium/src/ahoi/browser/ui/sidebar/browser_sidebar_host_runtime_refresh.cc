// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"

namespace ahoi::sidebar {

void BrowserSidebarHostView::ScheduleRuntimePresentationRefresh(bool coalesce) {
  const SidebarRuntimeRefreshGate::ScheduleAction action =
      coalesce
          ? runtime_refresh_.gate.RequestCoalesced(IsSidebarDragActive())
          : runtime_refresh_.gate.RequestImmediate(IsSidebarDragActive());
  if (action == SidebarRuntimeRefreshGate::ScheduleAction::kNone) {
    return;
  }
  const uint64_t generation = ++runtime_refresh_.generation;
  if (action ==
      SidebarRuntimeRefreshGate::ScheduleAction::kStartCoalescedTimer) {
    runtime_refresh_.coalesce_timer.Start(
        FROM_HERE, kTabMetadataRefreshCoalesceDelay,
        base::BindOnce(
            &BrowserSidebarHostView::RunScheduledRuntimePresentationRefresh,
            weak_ptr_factory_.GetWeakPtr(), generation));
    return;
  }
  runtime_refresh_.coalesce_timer.Stop();
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &BrowserSidebarHostView::RunScheduledRuntimePresentationRefresh,
          weak_ptr_factory_.GetWeakPtr(), generation));
}

void BrowserSidebarHostView::RunScheduledRuntimePresentationRefresh(
    uint64_t generation) {
  if (generation != runtime_refresh_.generation) {
    return;
  }
  RefreshRuntimePresentation();
  if (!runtime_refresh_.auxiliary_ready || !session_bridge_ ||
      !session_bridge_->is_ready() || !GetWidget()) {
    return;
  }
  // The profile can finish loading before a window exists. Its first ready
  // sidebar consumes the notice once, even with multiple restored windows.
  const auto notice = session_bridge_->TakeRecoveryNotice();
  using Recovery = session::TabTreeRecoveryResult;
  if (notice.result == Recovery::kNotNeeded) {
    return;
  }
  auto event = toast::Event::kTabTreeNeedsRecovery;
  if (notice.result == Recovery::kRestored) {
    event = toast::Event::kTabTreeRecovered;
  } else if (notice.result == Recovery::kTooNewSchema) {
    event = toast::Event::kTabTreeTooNew;
  }
  toast::Show(browser_, event, {}, notice.age_days);
}

void BrowserSidebarHostView::PrimeRuntimeAuxiliaryPresentation() {
  runtime_refresh_.auxiliary_prime_scheduled = false;
  if (runtime_refresh_.auxiliary_ready) {
    return;
  }
  runtime_refresh_.auxiliary_ready = true;
  if (profile_sync_service_ && !profile_sync_ui_attached_) {
    // Mark attachment before registering: AddObserver publishes its current
    // snapshots synchronously and may re-enter the sidebar refresh path.
    profile_sync_ui_attached_ = true;
    profile_sync_service_->AttachUiBridge(session_bridge_);
    profile_sync_service_->AddObserver(this);
  }
  ScheduleRuntimePresentationRefresh();
}

bool BrowserSidebarHostView::IsSidebarDragActive() const {
  return dragged_node_id_.has_value() ||
         dragged_runtime_tab_handle_.has_value() ||
         sidebar_split_resize_active_;
}

void BrowserSidebarHostView::MaybeScheduleDeferredRuntimePresentationRefresh() {
  if (runtime_refresh_.gate.ConsumeDeferredAfterDrag(IsSidebarDragActive())) {
    ScheduleRuntimePresentationRefresh();
  }
}

}  // namespace ahoi::sidebar
