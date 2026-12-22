// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/workspace_structure_controller.h"

#include <algorithm>

#include "ahoi/browser/resource_policy/resource_policy_service.h"
#include "ahoi/browser/resource_policy/resource_policy_service_factory.h"
#include "ahoi/browser/session/native_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/token.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"

namespace ahoi::session {
namespace {

sync::SharedSplitMetadata Metadata(const sync::SplitGroupRecord& record) {
  return {record.id, record.workspace_id, record.topology, record.ratios};
}

}  // namespace

bool ArchiveCloseTokenLive(base::TimeTicks marked, base::TimeTicks now) {
  return now - marked < kArchiveCloseGrace;
}

// static
void WorkspaceStructureController::FinishArchiveCloseWhenClosed(
    base::WeakPtr<WorkspaceStructureController> owner,
    std::vector<base::WeakPtr<content::WebContents>> closing,
    std::vector<std::string> split_tokens,
    base::TimeTicks deadline,
    base::OnceCallback<void(bool)> done) {
  std::erase_if(closing, [](const auto& contents) { return !contents; });
  if (owner && !closing.empty() && base::TimeTicks::Now() < deadline &&
      !browser_shutdown::HasShutdownStarted()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&FinishArchiveCloseWhenClosed, owner,
                       std::move(closing), std::move(split_tokens), deadline,
                       std::move(done)),
        base::Milliseconds(250));
    return;
  }
  if (owner) {
    // The pages are gone, so their split removals have been observed; a
    // later manual dissolve of such a split tombstones its record again.
    for (const std::string& token : split_tokens) {
      owner->archive_closing_splits_.erase(token);
    }
  }
  // The archive entry stands either way; `true` means its pages closed.
  std::move(done).Run(closing.empty());
}

bool TabStripChangeInvalidatesStructure(TabStripModelChange::Type type) {
  return type != TabStripModelChange::kSelectionOnly;
}

bool TreeChangeInvalidatesStructure(tab_tree::MutationKind kind) {
  // kRenamed covers titles, URLs, homes and folder presentation; none of them
  // is part of a split or archive record's membership.
  return kind != tab_tree::MutationKind::kRenamed;
}

bool ResourceChangeInvalidatesStructure(bool was_protected,
                                        bool now_protected) {
  return now_protected && !was_protected;
}

std::optional<base::TimeDelta> StructurePersistRetryDelay(int attempt) {
  // 250 ms (the tree persistence debounce), doubling to 8 s, six attempts.
  constexpr int kMaxAttempts = 6;
  if (attempt < 0 || attempt >= kMaxAttempts) {
    return std::nullopt;
  }
  return std::min(base::Milliseconds(250) * (1 << attempt), base::Seconds(8));
}

WorkspaceStructureController::WorkspaceStructureController(
    SessionBridge* bridge,
    Profile* profile)
    : bridge_(bridge),
      bridge_lifetime_(bridge->GetWeakPtrForSync()),
      profile_(profile),
      sync_(sync::ProfileSyncServiceFactory::GetForProfile(profile)),
      resources_(resource_policy::ResourcePolicyServiceFactory::GetForProfile(
          profile)),
      clock_(sync_ ? sync_->local_device_id().AsLowercaseString()
                   : base::Uuid::GenerateRandomV4().AsLowercaseString()) {}

WorkspaceStructureController::~WorkspaceStructureController() {
  scope_->alive.store(false);
  weak_factory_.InvalidateWeakPtrs();
  if (observing_sync_) {
    sync_->RemoveObserver(this);
  }
}

void WorkspaceStructureController::Initialize() {
  if (observing_sync_ || !sync_ || !resources_) {
    return;
  }
  const auto raw = bridge_->tab_tree_store()->ReadWorkspaceStructureState();
  const auto decoded = raw ? DecodeWorkspaceStructureState(*raw) : std::nullopt;
  if (!decoded) {
    return;
  }
  state_ = *decoded;
  for (const auto& [id, entry] : state_.entries) {
    // The previous process's publication lease ended with it. A split starts
    // over from its record; an archive action is never replayed by itself.
    if (!entry.pending.empty())
      AbandonPublication(id);
  }
  clock_.Restore(state_.clock);
  sync_->AddObserver(this);
  observing_sync_ = true;
  resource_subscription_ =
      resources_->AddStatusChangedCallback(base::BindRepeating(
          [](base::WeakPtr<WorkspaceStructureController> owner,
             tabs::TabInterface* tab,
             const resource_policy::TabResourceStatus&) {
            if (owner)
              owner->OnResourceStatusChanged(tab);
          },
          weak_factory_.GetWeakPtr()));
  restored_subscription_ =
      SessionRestore::RegisterOnSessionRestoredCallback(base::BindRepeating(
          [](base::WeakPtr<WorkspaceStructureController> owner,
             Profile* profile, int) {
            if (owner && owner->profile_ == profile)
              owner->Schedule();
          },
          weak_factory_.GetWeakPtr()));
  Schedule();
}

sync::SyncAuthorization WorkspaceStructureController::LocalAuthority() const {
  return base::BindRepeating(
      [](std::shared_ptr<Scope> state, uint64_t epoch) {
        return state->alive.load() && state->epoch.load() == epoch;
      },
      scope_, scope_->epoch.load());
}

std::vector<base::WeakPtr<BrowserWindowInterface>>
WorkspaceStructureController::Windows() const {
  std::vector<base::WeakPtr<BrowserWindowInterface>> result;
  if (auto* collection = ProfileBrowserCollection::GetForProfile(profile_)) {
    collection->ForEach(
        [&result](BrowserWindowInterface* browser) {
          if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              !browser->IsDeleteScheduled())
            result.push_back(browser->GetWeakPtr());
          return true;
        },
        BrowserCollection::Order::kCreation, false);
  }
  return result;
}

void WorkspaceStructureController::OnNativeChanged() {
  if (scope_->applying) {
    return;
  }
  persist_retry_attempt_ = 0;
  publish_retry_attempt_ = 0;
  scope_->epoch.fetch_add(1);
  Schedule();
}

void WorkspaceStructureController::OnNativeMetadataChanged() {
  if (scope_->applying) {
    return;
  }
  persist_retry_attempt_ = 0;
  Schedule();
}

void WorkspaceStructureController::OnResourceStatusChanged(
    tabs::TabInterface* tab) {
  if (!tab || !resources_) {
    OnNativeMetadataChanged();
    return;
  }
  const bool now_protected = !resources_->CanArchiveTab(tab);
  const bool was_protected = protected_tabs_.contains(tab->GetHandle());
  if (now_protected) {
    protected_tabs_.insert(tab->GetHandle());
  } else {
    protected_tabs_.erase(tab->GetHandle());
  }
  if (ResourceChangeInvalidatesStructure(was_protected, now_protected)) {
    OnNativeChanged();
  } else {
    OnNativeMetadataChanged();
  }
}

void WorkspaceStructureController::OnSplitChanged(
    const SplitTabChange& change) {
  if (scope_->applying || browser_shutdown::IsTryingToQuit() ||
      SessionRestore::IsRestoring(profile_) || change.model->closing_all()) {
    return;
  }
  if (change.type == SplitTabChange::Type::kRemoved &&
      change.GetRemovedChange()->reason() ==
          SplitTabChange::SplitTabRemoveReason::kSplitTabRemoved) {
    const auto closing =
        archive_closing_splits_.find(change.split_id.ToString());
    if (closing != archive_closing_splits_.end()) {
      const bool by_archive =
          ArchiveCloseTokenLive(closing->second, base::TimeTicks::Now());
      archive_closing_splits_.erase(closing);
      if (by_archive) {
        // Handoff 011 S2: the archive closed this split's pages. The split
        // record stays live so restoring the archive can materialize it.
        OnNativeChanged();
        return;
      }
    }
  }
  changed_native_splits_.insert(change.split_id.ToString());
  if (change.type == SplitTabChange::Type::kRemoved &&
      change.GetRemovedChange()->reason() ==
          SplitTabChange::SplitTabRemoveReason::kSplitTabRemoved) {
    pending_removed_native_splits_.insert(change.split_id.ToString());
  }
  OnNativeChanged();
}

void WorkspaceStructureController::Schedule() {
  if (scheduled_) {
    return;
  }
  scheduled_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WorkspaceStructureController::Refresh,
                                weak_factory_.GetWeakPtr()));
}

bool WorkspaceStructureController::Stamp(sync::SyncRecord* record,
                                         const sync::SyncRecord* previous) {
  const auto stamp = clock_.Tick();
  std::visit([&](auto& r) { r.version = {.stamp = stamp}; }, *record);
  if (!sync::StampLocalMutation(previous, record)) {
    return false;
  }
  std::string canonical;
  if (!sync::SerializeRecord(*record, &canonical))
    return false;
  dirty_ = true;
  return true;
}

void WorkspaceStructureController::Refresh() {
  scheduled_ = false;
  std::erase_if(protected_tabs_,
                [](const tabs::TabHandle& handle) { return !handle.Get(); });
  // Handoff 058: a token whose pages did not close in time is dropped, so a
  // later manual dissolve of that split tombstones its record again.
  const base::TimeTicks now = base::TimeTicks::Now();
  std::erase_if(archive_closing_splits_, [now](const auto& item) {
    return !ArchiveCloseTokenLive(item.second, now);
  });
  // The commit in flight may predate this change; run again once it ends.
  refresh_missed_ |= persisting_;
  if (!observing_sync_ || !bridge_lifetime_ || !bridge_->is_ready() ||
      persisting_ || SessionRestore::IsRestoring(profile_)) {
    return;
  }
  if (!initialized_) {
    MaterializeSplits(LocalAuthority());
    if (!bridge_lifetime_) {
      return;
    }
    initialized_ = true;
  }
  CaptureSplits();
  TombstoneRemovedSplits();
  if (dirty_) {
    Persist(LocalAuthority(),
            base::BindOnce(
                [](base::WeakPtr<WorkspaceStructureController> owner, bool ok) {
                  if (!owner || !ok) {
                    return;
                  }
                  owner->MaterializeSplits(owner->LocalAuthority());
                  owner->ReconcileArchives(owner->LocalAuthority());
                  owner->ScanArchiveDeadline();
                  owner->ReadRemote();
                },
                weak_factory_.GetWeakPtr()));
    return;
  }
  MaterializeSplits(LocalAuthority());
  if (!bridge_lifetime_) {
    return;
  }
  ReconcileArchives(LocalAuthority());
  ScanArchiveDeadline();
  ReadRemote();
}

bool WorkspaceStructureController::MaterializeSplitForActivation(
    const base::Uuid& member_node_id) {
  if (!bridge_lifetime_ || !bridge_->is_ready()) {
    return false;
  }
  const auto lifetime = weak_factory_.GetWeakPtr();
  const auto scope = scope_;
  base::AutoReset<int> applying(&scope->applying, scope->applying + 1);
  for (auto& [id, entry] : state_.entries) {
    const auto* record = std::get_if<sync::SplitGroupRecord>(&entry.record);
    if (!record || record->tombstone ||
        pending_removed_native_splits_.contains(entry.native_split_token) ||
        std::ranges::find(record->topology.member_ids, member_node_id) ==
            record->topology.member_ids.end()) {
      continue;
    }
    for (const auto& member : record->topology.member_ids) {
      if (bridge_->tab_tree_store()->IsNodeArchived(member)) {
        return false;
      }
    }
    std::optional<split_tabs::SplitTabId> native;
    if (const auto token = base::Token::FromString(entry.native_split_token)) {
      native = split_tabs::SplitTabId::FromRawToken(*token);
    }
    auto applied = split_tabs::SplitTabId::CreateEmpty();
    const bool materialized =
        MaterializeNativeSplit(*bridge_, Metadata(*record), native, &applied,
                               LocalAuthority(), /*user_initiated=*/true);
    if (!lifetime) {
      return false;
    }
    if (materialized) {
      entry.native_split_token = applied.ToString();
      entry.observed_split = Metadata(*record);
      dirty_ = true;
      Schedule();
    }
    return materialized;
  }
  return false;
}

void WorkspaceStructureController::MaterializeSplits(
    sync::SyncAuthorization authority) {
  const auto lifetime = weak_factory_.GetWeakPtr();
  const auto scope = scope_;
  base::AutoReset<int> applying(&scope->applying, scope->applying + 1);
  // Dissolve first: a pane that moved to a new split is still held by its old
  // one, and the entries are ordered by random ids.
  for (const bool dissolve : {true, false}) {
    MaterializeSplitEntries(dissolve, authority);
    if (!lifetime || !bridge_lifetime_ || !authority.Run()) {
      return;
    }
  }
  if (dirty_)
    Schedule();
}

void WorkspaceStructureController::MaterializeSplitEntries(
    bool dissolve,
    const sync::SyncAuthorization& authority) {
  const auto lifetime = weak_factory_.GetWeakPtr();
  for (auto& [id, entry] : state_.entries) {
    if (!authority.Run() || !bridge_lifetime_) {
      return;
    }
    const auto* record = std::get_if<sync::SplitGroupRecord>(&entry.record);
    // A previous write can finish before the posted removal is captured.
    // Do not reassemble a split from its old record in that interval.
    if (!record || record->tombstone != dissolve ||
        pending_removed_native_splits_.contains(entry.native_split_token)) {
      continue;
    }
    auto original = authority;
    const bool previously_materialized =
        !record->tombstone && entry.observed_split == Metadata(*record);
    if (!local_changes_.contains(id) && !entry.baseline.empty() &&
        !previously_materialized) {
      const auto remote = remote_authorities_.find(id);
      if (remote == remote_authorities_.end() || !remote->second.Run())
        continue;
      original = remote->second;
    }
    std::optional<split_tabs::SplitTabId> native;
    if (const auto token = base::Token::FromString(entry.native_split_token)) {
      native = split_tabs::SplitTabId::FromRawToken(*token);
    }
    if (record->tombstone) {
      // Dissolving keeps every page, its form state and the active tab, so it
      // applies at once. Waiting for archivable panes left dissolved splits
      // standing for good: restored, never loaded pages are not archivable.
      if (!original.Run())
        continue;
      for (auto browser : Windows()) {
        if (native && browser &&
            browser->GetTabStripModel()->ContainsSplit(*native)) {
          browser->GetTabStripModel()->RemoveSplit(*native);
          if (!lifetime || !bridge_lifetime_ || !original.Run())
            return;
        }
      }
      continue;
    }
    bool archived = false;
    for (const auto& member : record->topology.member_ids) {
      archived |= bridge_->tab_tree_store()->IsNodeArchived(member);
    }
    if (archived) {
      continue;
    }
    auto applied = split_tabs::SplitTabId::CreateEmpty();
    const bool materialized = MaterializeNativeSplit(
        *bridge_, Metadata(*record), native, &applied, original);
    if (!lifetime)
      return;
    if (!materialized && applied != split_tabs::SplitTabId::CreateEmpty() &&
        entry.native_split_token != applied.ToString()) {
      // Partial upstream notifications are never recaptured as fresh user
      // intent. Keep the logical binding and retry its unchanged metadata.
      entry.native_split_token = applied.ToString();
      dirty_ = true;
    }
    if (materialized) {
      const auto observed = Metadata(*record);
      if (entry.native_split_token != applied.ToString() ||
          entry.observed_split != observed) {
        entry.native_split_token = applied.ToString();
        entry.observed_split = observed;
        dirty_ = true;
      }
    }
    if (!bridge_lifetime_)
      return;
  }
}

void WorkspaceStructureController::Persist(
    sync::SyncAuthorization authority,
    base::OnceCallback<void(bool)> done,
    std::optional<tab_tree::TabTreeSnapshot> tree) {
  if (persisting_ || !bridge_lifetime_) {
    std::move(done).Run(false);
    return;
  }
  state_.clock = clock_.last();
  const auto encoded = EncodeWorkspaceStructureState(state_);
  if (!encoded) {
    std::move(done).Run(false);
    return;
  }
  persisting_ = true;
  bridge_->CommitWorkspaceStructureState(
      *encoded, std::move(authority),
      base::BindOnce(
          [](base::WeakPtr<WorkspaceStructureController> owner,
             std::string encoded, base::OnceCallback<void(bool)> done,
             bool ok) {
            if (!owner) {
              std::move(done).Run(false);
              return;
            }
            owner->persisting_ = false;
            if (ok && EncodeWorkspaceStructureState(owner->state_) == encoded)
              owner->dirty_ = false;
            if (ok) {
              owner->persist_retry_attempt_ = 0;
            }
            if (!owner->pending_removed_native_splits_.empty() ||
                owner->remote_changed_ || owner->refresh_missed_) {
              owner->refresh_missed_ = false;
              owner->Schedule();
            }
            std::move(done).Run(ok);
            // After `done`, which may roll back a failed import, so a retry
            // only persists what remains local state (Crest 142 R1).
            if (!ok && owner && owner->dirty_ && owner->bridge_lifetime_) {
              if (const auto delay = StructurePersistRetryDelay(
                      owner->persist_retry_attempt_++)) {
                owner->persist_retry_timer_.Start(
                    FROM_HERE, *delay,
                    base::BindOnce(&WorkspaceStructureController::Schedule,
                                   owner));
              }
            }
          },
          weak_factory_.GetWeakPtr(), *encoded, std::move(done)),
      std::move(tree));
}

void WorkspaceStructureController::OnAhoiDeviceTabsChanged(
    const sync::DeviceTabsSnapshot&) {
  Schedule();
}
void WorkspaceStructureController::OnAhoiWorkspaceStructureChanged() {
  remote_changed_ = true;
  Schedule();
}
void WorkspaceStructureController::OnAhoiSyncStatusChanged(
    const sync::SyncTransportStatus&) {
  Schedule();
}

}  // namespace ahoi::session
