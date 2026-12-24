// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <limits>
#include <set>
#include <utility>

#include "ahoi/browser/sync/device_tabs_service.h"
#include "ahoi/browser/sync/profile_sync_backend.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/sync_policy.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"

namespace ahoi::sync {

// Push can arrive minutes late. Use the existing incremental fetch while a
// second device is live, with a short burst after either Mac changes tabs.
// A one-shot timer waits for completion instead of queuing periodic callbacks.
void ProfileSyncService::ScheduleAutomaticSync(bool failed) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null()) {
    return;
  }
  const auto now = base::Time::Now();
  auto delay = base::Minutes(5);
  const auto& status = transport_status_;
  const bool ready =
      !failed && ui_bridge_ && status.enabled && status.provider_available &&
      !status.account_transition_pending && !status.zone_recovery_pending &&
      status.key_setup_issue.empty() && status.local_store_issue.empty() &&
      status.retry.next_attempt <= now;
  if (ready &&
      std::ranges::any_of(snapshot_.sessions, [&](const auto& peer) {
        return peer.device_id.is_valid() && peer.device_id != local_device_id_ &&
               peer.last_seen <= now + base::Minutes(1) &&
               DeviceTabsService::IsRemoteSessionActionable(peer, now);
      })) {
    const auto recent = [now](const RemoteTabRecord& tab) {
      return tab.selected_in_window && !tab.tombstone && !tab.is_incognito &&
             tab.last_active <= now && now - tab.last_active < base::Minutes(2);
    };
    const bool active =
        (!last_activation_refresh_.is_null() &&
         base::TimeTicks::Now() - last_activation_refresh_ < base::Minutes(2)) ||
        std::ranges::any_of(snapshot_.local_tabs, recent) ||
        std::ranges::any_of(snapshot_.remote_tabs, recent);
    delay = active ? base::Seconds(5) : base::Seconds(30);
    last_live_peer_ = base::TimeTicks::Now();
  } else if (ready && !last_live_peer_.is_null() &&
             base::TimeTicks::Now() - last_live_peer_ <
                 kRemoteSessionActionableAge) {
    // A device that just quit is often only restarting.
    delay = base::Seconds(30);
  }
  if (!failed && status.retry.next_attempt > now) {
    // Try again when the pump may, not at the next multiple of five minutes.
    delay = std::clamp(status.retry.next_attempt - now, base::Seconds(5), delay);
  }
  if (!sync_timer_.IsRunning() || sync_timer_.GetCurrentDelay() != delay) {
    sync_timer_.Start(FROM_HERE, delay, this, &ProfileSyncService::SyncNow);
  }
}

bool ProfileSyncService::RefreshTabsOnActivation() {
  // Push delivery can trail the user switching Macs. The existing background
  // pass includes our incremental zone fetch and respects transport backoff.
  constexpr auto kCooldown = base::Seconds(15);
  const auto now = base::TimeTicks::Now();
  if (shutting_down_ || !initialized_ || !sync_enabled_ || backend_.is_null() ||
      (!last_activation_refresh_.is_null() &&
       now - last_activation_refresh_ < kCooldown)) {
    return false;
  }
  last_activation_refresh_ = now;
  SyncNow();
  return true;
}

void ProfileSyncService::OnResume() {
  last_activation_refresh_ = {};
  std::ignore = RefreshTabsOnActivation();
}

void ProfileSyncService::CancelSharedTabCapture() {
  shared_capture_cancelled_->store(true, std::memory_order_release);
  pending_window_captures_.clear();
  shared_capture_submitted_ = false;
}

void ProfileSyncService::StopSharedTabs() {
  CancelSharedTabCapture();
  shared_tab_provenance_.clear();
  linked_workspace_claims_.clear();
  registered_window_keys_.clear();
  pending_detached_window_closes_.clear();
  detached_window_closes_in_flight_.clear();
  shared_projection_pending_ = false;
  shared_projection_requested_ = false;
  capture_after_projection_ = false;
  native_tree_cancelled_->store(true, std::memory_order_release);
  native_tree_cancelled_ = std::make_shared<std::atomic<bool>>(false);
  ++native_tree_revision_;
  SetSharedTabState({});
}

void ProfileSyncService::SetSharedTabState(SharedTabSyncState state) {
  if (state.projection_ready &&
      (!ui_bridge_ || !ui_bridge_->GetSharedTabNativeSupport().projection)) {
    state = {.issue = SharedTabSyncIssue::kNativeNotReady};
  }
  if (state == shared_tab_state_) {
    return;
  }
  const bool reopened = !shared_tab_state_.write_allowed && state.write_allowed;
  shared_tab_state_ = std::move(state);
  if (!shared_tab_state_.write_allowed) {
    CancelSharedTabCapture();
  }
  if (!shared_tab_state_.projection_ready) {
    shared_tab_provenance_.clear();
    linked_workspace_claims_.clear();
  }
  for (Observer& observer : observers_) {
    observer.OnAhoiSharedTabSyncStateChanged(shared_tab_state_);
  }
  if (reopened) {
    if (registered_window_keys_.empty()) {
      CloseDetachedWindows();
    }
    ScheduleLocalPublish();  // Fresh capture, never replay pre-recovery
                             // vectors.
  }
}

void ProfileSyncService::UpdateSharedTabNativeSupport() {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null()) {
    return;
  }
  auto support = ui_bridge_ ? ui_bridge_->GetSharedTabNativeSupport()
                            : SharedTabNativeSupport();
  // Implementation support is not the readiness of a particular snapshot.
  // Pending local disk persistence defers Export, not capability admission;
  // treating it as unsupported here could latch the initial bridge off forever.
  // Default bridges still explicitly report no implemented native support.
  backend_.AsyncCall(&ProfileSyncBackend::SetSharedTabNativeSupport)
      .WithArgs(support)
      .Then(base::BindOnce(&ProfileSyncService::OnSharedTabSupportUpdated,
                           backend_weak_ptr_factory_.GetWeakPtr()));
}

void ProfileSyncService::OnSharedTabSupportUpdated(
    std::optional<SyncStateSnapshot> state) {
  OnBackendState(std::move(state));
  SyncNow();  // Device/capability ACK is a real transport result, not queue
              // size.
}

void ProfileSyncService::RequestSharedTabCapture(std::string window_key) {
  if (shutting_down_ || window_key.empty()) {
    return;
  }
  pending_detached_window_closes_.erase(window_key);
  detached_window_closes_in_flight_.erase(window_key);
  registered_window_keys_.insert(std::move(window_key));
  CancelSharedTabCapture();
  ScheduleLocalPublish();
}

void ProfileSyncService::PublishWindowTabs(std::string window_key,
                                           std::vector<LocalTabState> tabs) {
  // This obsolete caller cannot attest generation/completeness. In particular,
  // an empty vector must not become a close-all event during native
  // integration.
  std::ignore = tabs;
  RequestSharedTabCapture(std::move(window_key));
}

void ProfileSyncService::RemoveWindowTabs(const std::string& window_key) {
  if (!registered_window_keys_.erase(window_key)) {
    return;
  }
  CancelSharedTabCapture();
  publish_timer_.Stop();
  if (sync_enabled_ && !shutting_down_ && !backend_.is_null()) {
    // A closed window has no open tabs left, so its Presence rows are closed
    // too. The shared pages themselves stay: closing a window is not deleting.
    pending_detached_window_closes_.insert(window_key);
    if (registered_window_keys_.empty()) {
      CloseDetachedWindows();
    } else {
      // A remaining window may be unable to report itself for a while.
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&ProfileSyncService::CloseDetachedWindows,
                         backend_weak_ptr_factory_.GetWeakPtr()),
          base::Seconds(5));
    }
  }
  // Commands cannot target runtime keys whose host is no longer attached.
  const auto detached = window_tabs_.find(window_key);
  if (detached != window_tabs_.end()) {
    for (const auto& tab : detached->second) {
      local_tab_keys_by_sync_id_.erase(tab.sync_id);
    }
  }
  ScheduleLocalPublish();
}

void ProfileSyncService::ScheduleLocalPublish() {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null() ||
      !shared_tab_state_.write_allowed || registered_window_keys_.empty()) {
    return;
  }
  // Keep the capture delay bounded from the first visible tab mutation. A
  // trailing-only debounce can be reset indefinitely by title, loading, and
  // selection notifications while somebody is actively browsing. The first
  // snapshot is still coalesced for a short interval, and a later mutation
  // during an in-flight capture schedules its own fresh generation.
  if (publish_timer_.IsRunning()) {
    return;
  }
  publish_timer_.Start(FROM_HERE, base::Milliseconds(50), this,
                       &ProfileSyncService::PublishCombinedLocalTabs);
}

void ProfileSyncService::PublishCombinedLocalTabs() {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null() || !ui_bridge_ ||
      !shared_tab_state_.write_allowed || registered_window_keys_.empty()) {
    return;
  }
  if (capture_after_projection_ || shared_projection_pending_) {
    capture_after_projection_ = true;
    RefreshSharedTabProjection();
    return;  // Publish only after local Page intents/remote projection settle.
  }
  CancelSharedTabCapture();
  CHECK_LT(shared_capture_generation_, std::numeric_limits<uint64_t>::max());
  ++shared_capture_generation_;
  shared_capture_cancelled_ = std::make_shared<std::atomic<bool>>(false);
  // SequenceBound preserves this ordering even when native hosts answer
  // synchronously. Begin captures the original backend account/key authority.
  backend_.AsyncCall(&ProfileSyncBackend::BeginSharedTabCapture)
      .WithArgs(shared_capture_generation_);
  ui_bridge_->RequestSharedTabCapture(shared_capture_generation_);
}

void ProfileSyncService::PublishSharedTabCapture(std::string window_key,
                                                 LocalTabCapture capture) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null() ||
      !registered_window_keys_.contains(window_key) || !capture.generation ||
      capture.generation != shared_capture_generation_ ||
      shared_capture_submitted_ ||
      shared_capture_cancelled_->load(std::memory_order_acquire)) {
    return;
  }
  if (capture.status != LocalTabCaptureStatus::kComplete) {
    CancelSharedTabCapture();
    auto state = shared_tab_state_;
    state.issue = SharedTabSyncIssue::kCaptureDeferred;
    SetSharedTabState(std::move(state));
    return;
  }
  pending_window_captures_.insert_or_assign(std::move(window_key),
                                            std::move(capture));
  if (pending_window_captures_.size() != registered_window_keys_.size()) {
    return;
  }
  SharedTabCaptureRequest request;
  request.capture.generation = shared_capture_generation_;
  request.capture.status = LocalTabCaptureStatus::kComplete;
  std::set<base::Uuid> identities;
  std::set<std::string> keys;
  bool valid = true;
  for (auto& [window, response] : pending_window_captures_) {
    auto& window_keys = request.window_keys[window];
    for (auto& tab : response.tabs) {
      auto found = tab_sync_ids_.find(tab.stable_key);
      if (found == tab_sync_ids_.end()) {
        const auto id = tab.sync_id.is_valid() ? tab.sync_id
                                               : base::Uuid::GenerateRandomV4();
        found = tab_sync_ids_.emplace(tab.stable_key, id).first;
      } else if (tab.sync_id.is_valid() && tab.sync_id != found->second) {
        valid = false;
      }
      tab.sync_id = found->second;
      valid &= !tab.stable_key.empty() && keys.insert(tab.stable_key).second &&
               identities.insert(tab.sync_id).second;
      window_keys.insert(tab.stable_key);
      request.capture.tabs.push_back(tab);
    }
  }
  if (!valid) {
    CancelSharedTabCapture();
    auto state = shared_tab_state_;
    state.issue = SharedTabSyncIssue::kInvalidCapture;
    SetSharedTabState(std::move(state));
    return;
  }
  request.authorization = base::BindRepeating(
      [](std::shared_ptr<std::atomic<bool>> profile_cancelled,
         std::shared_ptr<std::atomic<bool>> capture_cancelled) {
        return !profile_cancelled->load(std::memory_order_acquire) &&
               !capture_cancelled->load(std::memory_order_acquire);
      },
      profile_scope_cancelled_, shared_capture_cancelled_);
  shared_capture_submitted_ = true;
  backend_.AsyncCall(&ProfileSyncBackend::ApplySharedTabCapture)
      .WithArgs(std::move(request))
      .Then(base::BindOnce(&ProfileSyncService::OnSharedTabCaptureApplied,
                           backend_weak_ptr_factory_.GetWeakPtr()));
}

void ProfileSyncService::OnSharedTabCaptureApplied(
    SharedTabCaptureResult result) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null() ||
      result.generation != shared_capture_generation_ ||
      shared_capture_cancelled_->load(std::memory_order_acquire)) {
    return;
  }
  if (result.disposition != SharedTabCaptureDisposition::kApplied ||
      !result.authorization || !result.authorization.Run()) {
    CancelSharedTabCapture();
    SetSharedTabState(std::move(result.readiness));
    return;
  }
  std::set<std::string> replaced_keys;
  for (auto& [window, response] : pending_window_captures_) {
    const auto old = window_tabs_.find(window);
    if (old != window_tabs_.end()) {
      for (const auto& tab : old->second) {
        replaced_keys.insert(tab.stable_key);
      }
    }
    window_tabs_.insert_or_assign(window, std::move(response.tabs));
  }
  local_tab_keys_by_sync_id_.clear();
  for (const auto& [window, tabs] : window_tabs_) {
    for (const auto& tab : tabs) {
      replaced_keys.erase(tab.stable_key);
      if (registered_window_keys_.contains(window)) {
        local_tab_keys_by_sync_id_[tab.sync_id] = tab.stable_key;
      }
    }
  }
  for (const auto& key : replaced_keys) {
    tab_sync_ids_.erase(key);
  }
  pending_window_captures_.clear();
  SetSharedTabState(std::move(result.readiness));
  OnBackendSnapshot(std::move(result.snapshot));
  if (result.needs_sync) {
    SyncNow();
  }
  CloseDetachedWindows();
}

// Closes the rows of every window that is gone. While another window is still
// attached this waits a moment for that window's next accepted capture: a tab
// dragged over keeps its row there instead of being closed and opened again.
void ProfileSyncService::CloseDetachedWindows() {
  const std::set<std::string> pending = pending_detached_window_closes_;
  for (const std::string& window_key : pending) {
    DispatchDetachedWindowClose(window_key);
  }
}

void ProfileSyncService::DispatchDetachedWindowClose(std::string window_key) {
  if (shutting_down_ || !sync_enabled_ || backend_.is_null() ||
      !shared_tab_state_.write_allowed ||
      registered_window_keys_.contains(window_key) ||
      !pending_detached_window_closes_.contains(window_key) ||
      !detached_window_closes_in_flight_.insert(window_key).second) {
    return;
  }
  backend_.AsyncCall(&ProfileSyncBackend::CloseDetachedWindow)
      .WithArgs(window_key)
      .Then(base::BindOnce(&ProfileSyncService::OnDetachedWindowClosed,
                           backend_weak_ptr_factory_.GetWeakPtr(),
                           std::move(window_key)));
}

void ProfileSyncService::OnDetachedWindowClosed(std::string window_key,
                                                SharedTabCaptureResult result) {
  detached_window_closes_in_flight_.erase(window_key);
  if (shutting_down_ || !sync_enabled_ || backend_.is_null()) {
    return;
  }
  if (registered_window_keys_.contains(window_key)) {
    return;
  }
  if (result.disposition != SharedTabCaptureDisposition::kApplied ||
      !result.authorization || !result.authorization.Run()) {
    pending_detached_window_closes_.insert(std::move(window_key));
    SetSharedTabState(std::move(result.readiness));
    return;
  }
  pending_detached_window_closes_.erase(window_key);
  // Release the identities of the closed tabs, not of those that moved on.
  if (auto closed = window_tabs_.extract(window_key)) {
    std::set<std::string> moved;
    for (const auto& [window, tabs] : window_tabs_) {
      for (const auto& tab : tabs) {
        moved.insert(tab.stable_key);
      }
    }
    for (const auto& tab : closed.mapped()) {
      if (!moved.contains(tab.stable_key)) {
        tab_sync_ids_.erase(tab.stable_key);
      }
    }
  }
  SetSharedTabState(std::move(result.readiness));
  if (result.snapshot) {
    OnBackendSnapshot(std::move(result.snapshot));
  }
  if (result.needs_sync) {
    SyncNow();
  }
}

}  // namespace ahoi::sync
