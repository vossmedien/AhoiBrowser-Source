// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/navigation_input_prefs.h"
#include "ahoi/browser/session/group_page_close.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/back_to_opener/back_to_opener_controller.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"

namespace ahoi {
tabs::TabInterface* SessionBridge::GetTabToActivateAfterClosing(
    const BrowserWindowInterface* browser,
    const tabs::TabInterface* closing) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !tab_tree_ready_ || !browser || !closing ||
      !navigation_input_prefs::IsCloseActivatesLastUsedTabEnabled(
          *profile_->GetPrefs())) {
    return nullptr;
  }
  BrowserWindowInterface* window_key =
      const_cast<BrowserWindowInterface*>(browser);
  const auto window = windows_.find(window_key);
  TabStripModel* model = window_key->GetTabStripModel();
  if (window == windows_.end() || !model ||
      window->second.tab_strip_model != model ||
      model->GetActiveTab() != closing) {
    return nullptr;
  }
  // Chromium announces the close (WillDetach) before it picks the next tab, so
  // the closing tab may be untracked already; being the active tab, it belongs
  // to the window's active Workspace.
  const auto closing_runtime =
      runtime_tabs_.find(const_cast<tabs::TabInterface*>(closing));
  const std::optional<base::Uuid> workspace_id =
      closing_runtime != runtime_tabs_.end()
          ? closing_runtime->second.workspace_id
          : GetActiveWorkspaceForWindow(window_key);
  if (!workspace_id.has_value()) {
    return nullptr;
  }
  // Tabs of this window in the closing tab's Workspace; another Workspace's
  // tab is never chosen, its own surface logic stays as it is.
  std::map<int32_t, tabs::TabInterface*> eligible;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    const auto runtime = runtime_tabs_.find(tab);
    if (tab != closing && runtime != runtime_tabs_.end() &&
        runtime->second.tab_strip_model == model &&
        runtime->second.workspace_id == workspace_id) {
      eligible.emplace(tab->GetHandle().raw_value(), tab);
    }
  }
  // K2: Back on a link-opened tab returns straight to its opener; going via
  // the last used tab first could wake a sleeping one.
  if (content::WebContents* opener =
          back_to_opener::BackToOpenerController::GetOpenerOfBackClose(
              closing->GetContents())) {
    tabs::TabInterface* opener_tab =
        tabs::TabInterface::MaybeGetFromContents(opener);
    return opener_tab && eligible.contains(opener_tab->GetHandle().raw_value())
               ? opener_tab
               : nullptr;
  }
  const auto awake = [&eligible](int32_t id) {
    content::WebContents* contents = eligible.at(id)->GetContents();
    // A restored background tab can still need its first load without
    // having been discarded. Selecting it would start that load.
    return contents && !contents->WasDiscarded() &&
           !contents->GetController().NeedsReload();
  };
  const std::optional<int32_t> target = window->second.mru.SuccessorOnClose(
      closing->GetHandle().raw_value(),
      [&eligible](int32_t id) { return eligible.contains(id); }, awake);
  if (target && awake(*target)) {
    return eligible.at(*target);
  }
  // With no activation history, keep Chromium's normal choice unless it
  // could wake a sleeping or unloaded tab.
  if (!target && std::ranges::all_of(eligible, [&](const auto& entry) {
        return awake(entry.first);
      })) {
    return nullptr;
  }
  // Only sleeping tabs were used before: an awake one that was never active,
  // nearest to the closing tab and right before left, wins over waking one.
  const int closing_index = model->GetIndexOfTab(closing);
  tabs::TabInterface* nearest_awake = nullptr;
  int nearest_distance = 0;
  for (const auto& [id, tab] : eligible) {
    const int index = model->GetIndexOfTab(tab);
    const int distance = std::abs(index - closing_index) * 2 -
                         (index > closing_index ? 1 : 0);
    if (awake(id) && (!nearest_awake || distance < nearest_distance)) {
      nearest_awake = tab;
      nearest_distance = distance;
    }
  }
  if (nearest_awake) {
    return nearest_awake;
  }
  return target ? eligible.at(*target) : nullptr;
}

bool SessionBridge::AllowsBackToOpener(const tabs::TabInterface* tab) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto runtime = runtime_tabs_.find(const_cast<tabs::TabInterface*>(tab));
  // A tab the bridge does not track yet has no saved node: it is temporary.
  return runtime == runtime_tabs_.end() || runtime->second.is_temporary;
}

bool SessionBridge::IsSharedBindingInvalidatedForTab(
    const tabs::TabInterface* tab) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto found = runtime_tabs_.find(const_cast<tabs::TabInterface*>(tab));
  return !shutting_down_ && found != runtime_tabs_.end() &&
         found->second.shared_binding_invalidated;
}

std::string SessionBridge::GetPresenceStableKeyForTab(
    const tabs::TabInterface* tab) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !tab) {
    return {};
  }
  const std::string handle =
      base::NumberToString(tab->GetHandle().raw_value());
  const auto found = runtime_tabs_.find(const_cast<tabs::TabInterface*>(tab));
  if (found == runtime_tabs_.end() || found->second.presence_generation == 0) {
    return base::StrCat({"runtime:", handle});
  }
  return base::StrCat(
      {"runtime:", base::NumberToString(found->second.presence_generation), ":",
       handle});
}

// A protected tab can remain open after its shared page was deleted. Rejoin
// only on explicit selection, never on restore, remote focus or passive refresh.
void SessionBridge::RejoinTemporaryTabOnUserActivation(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!is_ready() || !tab || !tab->IsActivated() || tab->IsPinned() ||
      !IsSharedBindingInvalidatedForTab(tab)) {
    return;
  }
  auto& runtime = runtime_tabs_.at(tab);
  if (!runtime.is_temporary || runtime.node_id || !runtime.workspace_id ||
      runtime.closing_with_deleted_workspace ||
      !WorkspaceExists(*runtime.workspace_id)) {
    return;
  }
  runtime.shared_binding_invalidated = false;
  runtime.pending_node_id = base::Uuid::GenerateRandomV4();
  ScheduleTreeNodeBinding(tab);
}

void SessionBridge::HandleTombstonedTabBinding(tabs::TabInterface* tab,
                                               base::Uuid node_id,
                                               bool invalidate_binding) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  bool close_remotely_tombstoned_temporary = false;
  if (invalidate_binding) {
    if (const auto runtime = runtime_tabs_.find(tab);
        runtime != runtime_tabs_.end()) {
      tab_tree::TreeNode node;
      const bool node_tombstoned_temporary =
          tab_tree_store_ &&
          tab_tree_store_->GetNode(node_id, &node) ==
              tab_tree::TabTreeStore::Result::kOk &&
          node.tombstone &&
          node.type == tab_tree::TreeNodeType::kSavedPage &&
          node.is_temporary && !node.parent_id.has_value() &&
          !tab_tree_store_->IsNodeArchived(node_id);
      close_remotely_tombstoned_temporary =
          synced_tombstoned_temporary_tabs_.has_value() &&
          runtime->second.is_temporary && node_tombstoned_temporary &&
          !tab->IsPinned();
      runtime->second.shared_binding_invalidated = true;
      ++runtime->second.presence_generation;
      runtime->second.presence_id = base::Uuid::GenerateRandomV4();
    }
  }
  UnbindTreeNodeFromTabInternal(tab, /*clear_workspace=*/false);
  if (close_remotely_tombstoned_temporary) {
    synced_tombstoned_temporary_tabs_->emplace_back(node_id, tab->GetWeakPtr());
  }
}

bool SessionBridge::CanAutoCloseRemotelyTombstonedTab(
    tabs::TabInterface* tab) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || browser_shutdown::IsTryingToQuit() || !tab ||
      tab->IsPinned()) {
    return false;
  }
  const auto runtime_it = runtime_tabs_.find(tab);
  if (runtime_it == runtime_tabs_.end()) {
    return false;
  }
  const RuntimeTabState& runtime = runtime_it->second;
  // Close only tabs that are still unbound temporary tabs invalidated by a
  // remote tombstone. Saving or navigating the tab clears the flag/rebinds it.
  if (!runtime.is_temporary || !runtime.shared_binding_invalidated ||
      runtime.node_id.has_value() || runtime.closing_with_deleted_workspace) {
    return false;
  }
  TabStripModel* model = runtime.tab_strip_model;
  if (!model || !model_windows_.contains(model) || model->closing_all() ||
      model->count() <= 1) {
    return false;
  }
  if (model->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
    return false;
  }
  // Protect the currently active tab in its window and any sibling pane
  // currently visible alongside it in the active split view.
  const tabs::TabInterface* active_tab = model->GetActiveTab();
  if (tab == active_tab || tab->IsActivated()) {
    return false;
  }
  if (active_tab && active_tab->GetSplit().has_value() &&
      tab->GetSplit() == active_tab->GetSplit()) {
    return false;
  }
  return runtime.web_contents != nullptr;
}

void SessionBridge::ScheduleCloseRemotelyTombstonedTemporaryTabs(
    std::vector<base::WeakPtr<tabs::TabInterface>> tabs) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || tabs.empty()) {
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&SessionBridge::CloseRemotelyTombstonedTemporaryTabs,
                     weak_ptr_factory_.GetWeakPtr(), std::move(tabs)));
}

void SessionBridge::CloseRemotelyTombstonedTemporaryTabs(
    std::vector<base::WeakPtr<tabs::TabInterface>> tabs) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || browser_shutdown::IsTryingToQuit()) {
    return;
  }
  struct Candidate {
    int index = -1;
    base::WeakPtr<tabs::TabInterface> tab;
  };
  std::set<const tabs::TabInterface*> seen;
  std::vector<Candidate> candidates;
  candidates.reserve(tabs.size());
  for (const base::WeakPtr<tabs::TabInterface>& weak_tab : tabs) {
    tabs::TabInterface* tab = weak_tab.get();
    if (!tab || !seen.insert(tab).second) {
      continue;
    }
    TabStripModel* model = FindTabStripModelForTab(tab);
    const int index = model ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab) {
      candidates.push_back({.index = index, .tab = weak_tab});
    }
  }
  // Close from highest index downward so removals do not shift earlier slots.
  std::ranges::stable_sort(candidates, std::ranges::greater{},
                           &Candidate::index);
  for (const Candidate& candidate : candidates) {
    tabs::TabInterface* tab = candidate.tab.get();
    if (!CanAutoCloseRemotelyTombstonedTab(tab)) {
      continue;
    }
    TabStripModel* model = FindTabStripModelForTab(tab);
    content::WebContents* contents = tab->GetContents();
    const int index = model ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (!model || !contents || index == TabStripModel::kNoTab) {
      continue;
    }
    if (contents->NeedToFireBeforeUnloadOrUnloadEvents()) {
      const uint64_t close_id = ++next_remote_tombstone_close_id_;
      auto weak_bridge = weak_ptr_factory_.GetWeakPtr();
      remote_tombstone_closes_.emplace(
          close_id,
          session::GroupPageClose::Ask(
              {contents},
              base::BindOnce(
                  [](base::WeakPtr<SessionBridge> bridge, uint64_t id,
                     base::WeakPtr<tabs::TabInterface> weak_tab,
                     bool all_agreed) {
                    if (!bridge) {
                      return;
                    }
                    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                        FROM_HERE,
                        base::BindOnce(
                            &SessionBridge::
                                OnRemoteTombstoneBeforeUnloadAnswered,
                            bridge, id, std::move(weak_tab), all_agreed));
                  },
                  weak_bridge, close_id, candidate.tab),
              /*auto_cancel=*/true));
      continue;
    }
    model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
  }
}

void SessionBridge::OnRemoteTombstoneBeforeUnloadAnswered(
    uint64_t close_id,
    base::WeakPtr<tabs::TabInterface> tab,
    bool all_agreed) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = remote_tombstone_closes_.find(close_id);
  if (it == remote_tombstone_closes_.end()) {
    return;
  }
  std::unique_ptr<session::GroupPageClose> group = std::move(it->second);
  remote_tombstone_closes_.erase(it);
  if (!all_agreed || !group || !CanAutoCloseRemotelyTombstonedTab(tab.get())) {
    return;
  }
  group->ClosePages();
}
}  // namespace ahoi
