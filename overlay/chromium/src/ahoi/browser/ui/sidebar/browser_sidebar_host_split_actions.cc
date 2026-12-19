// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"

namespace ahoi::sidebar {

std::vector<std::vector<base::Uuid>>
BrowserSidebarHostView::GetSplitSavedPageGroups() const {
  std::vector<std::vector<base::Uuid>> groups;
  if (!tab_strip_model_ || !session_bridge_) {
    return groups;
  }
  for (const split_tabs::SplitTabId split_id : tab_strip_model_->ListSplits()) {
    const split_tabs::SplitTabData* split_data =
        tab_strip_model_->GetSplitData(split_id);
    if (!split_data) {
      continue;
    }
    std::vector<base::Uuid> node_ids;
    node_ids.reserve(split_data->ListTabs().size());
    for (tabs::TabInterface* tab : split_data->ListTabs()) {
      // Normal tree rows can represent parented temporary/mixed units.
      // Keep C14 search's existing saved-node context-group contract.
      const auto node_id = discovery_state_.query.empty()
                               ? session_bridge_->FindSharedTreeNodeIdForTab(tab)
                               : session_bridge_->FindTreeNodeIdForTab(tab);
      if (node_id.has_value()) {
        node_ids.push_back(*node_id);
      }
    }
    if (node_ids.size() >= 2) {
      groups.push_back(std::move(node_ids));
    }
  }
  // Closed panes have no native split yet. Keep their saved workspace row
  // intact until the user chooses a pane. A live split always wins.
  if (!controller_ || !discovery_state_.query.empty()) {
    return groups;
  }
  const auto& model = controller_->view_model();
  for (const auto& split : runtime_refresh_.stored_splits) {
    const auto& members = split.topology.member_ids;
    if (model.workspace_id() != split.workspace_id ||
        !std::ranges::all_of(members, [&](const base::Uuid& id) {
          const auto* node = model.GetNode(id);
          auto* live = session_bridge_->FindTabByTreeNodeId(id);
          return node && !node->tombstone && !node->is_temporary &&
                 node->type == tab_tree::TreeNodeType::kSavedPage &&
                 node->workspace_id == split.workspace_id &&
                 model.GetRowForNode(id).has_value() &&
                 (!live || !live->IsSplit());
        })) {
      continue;
    }
    groups.push_back(members);
  }
  return groups;
}

std::optional<split_tabs::SplitTabVisualData>
BrowserSidebarHostView::GetSplitSavedPageVisualData(
    const std::vector<base::Uuid>& node_ids) const {
  if (node_ids.size() < 2 || !tab_strip_model_ || !session_bridge_) {
    return std::nullopt;
  }
  tabs::TabInterface* first =
      session_bridge_->FindTabByTreeNodeId(node_ids.front());
  if (!first || !first->GetSplit().has_value()) {
    for (const auto& split : runtime_refresh_.stored_splits) {
      if (split.topology.member_ids == node_ids) {
        return session::SplitVisuals(split);
      }
    }
    return std::nullopt;
  }
  TabStripModel* model = session_bridge_->FindTabStripModelForTab(first);
  const split_tabs::SplitTabData* split_data =
      model ? model->GetSplitData(*first->GetSplit()) : nullptr;
  if (!split_data || !split_data->visual_data() ||
      split_data->ListTabs().size() != node_ids.size()) {
    return std::nullopt;
  }
  const std::vector<tabs::TabInterface*> split_tabs = split_data->ListTabs();
  for (size_t index = 0; index < split_tabs.size(); ++index) {
    if (session_bridge_->FindSharedTreeNodeIdForTab(split_tabs[index]) !=
        std::optional<base::Uuid>(node_ids[index])) {
      return std::nullopt;
    }
  }
  return *split_data->visual_data();
}

std::vector<base::Uuid> BrowserSidebarHostView::GetMoveGroupNodeIds(
    const base::Uuid& source_node_id) const {
  tabs::TabInterface* source =
      session_bridge_->FindTabByTreeNodeId(source_node_id);
  if (!source || !source->IsSplit()) {
    // Match the exact presented group for a dormant split as well. This
    // also keeps drag previews and cross-workspace moves on the same IDs.
    for (const auto& group : GetSplitSavedPageGroups()) {
      if (std::ranges::contains(group, source_node_id)) {
        return group;
      }
    }
    return {source_node_id};
  }
  TabStripModel* model = session_bridge_->FindTabStripModelForTab(source);
  const split_tabs::SplitTabData* split_data =
      model ? model->GetSplitData(*source->GetSplit()) : nullptr;
  if (!split_data) {
    return {source_node_id};
  }
  std::vector<base::Uuid> node_ids;
  node_ids.reserve(split_data->ListTabs().size());
  for (tabs::TabInterface* tab : split_data->ListTabs()) {
    const std::optional<base::Uuid> node_id =
        session_bridge_->FindTreeNodeIdForTab(tab);
    if (!node_id.has_value()) {
      // Crest 142 R6: never move only the bound part of a split. An empty
      // group refuses the move until every member has its node.
      return {};
    }
    node_ids.push_back(*node_id);
  }
  return node_ids.size() > 1 ? node_ids
                             : std::vector<base::Uuid>{source_node_id};
}

bool BrowserSidebarHostView::ResizeSavedPageSplit(
    const std::vector<base::Uuid>& node_ids,
    size_t divider_index,
    double ratio,
    bool done_resizing) {
  const auto reject = [this, done_resizing]() {
    if (done_resizing) {
      sidebar_split_resize_active_ = false;
      MaybeScheduleDeferredRuntimePresentationRefresh();
    }
    return false;
  };
  if (node_ids.size() < 2 || !session_bridge_) {
    return reject();
  }
  tabs::TabInterface* first =
      session_bridge_->FindTabByTreeNodeId(node_ids.front());
  if (!first || !first->GetSplit().has_value() ||
      session_bridge_->FindTabStripModelForTab(first) != tab_strip_model_) {
    return reject();
  }
  const split_tabs::SplitTabData* split_data =
      tab_strip_model_->GetSplitData(*first->GetSplit());
  if (!split_data || split_data->ListTabs().size() != node_ids.size() ||
      divider_index >= node_ids.size() - 1u) {
    return reject();
  }
  const std::vector<tabs::TabInterface*> split_tabs = split_data->ListTabs();
  for (size_t index = 0; index < split_tabs.size(); ++index) {
    if (session_bridge_->FindSharedTreeNodeIdForTab(split_tabs[index]) !=
        std::optional<base::Uuid>(node_ids[index])) {
      return reject();
    }
  }
  return ResizeSidebarSplit(*first->GetSplit(), divider_index, ratio,
                            done_resizing);
}

bool BrowserSidebarHostView::ResizeSidebarSplit(split_tabs::SplitTabId split_id,
                                                size_t divider_index,
                                                double ratio,
                                                bool done_resizing) {
  if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
    if (done_resizing) {
      sidebar_split_resize_active_ = false;
      MaybeScheduleDeferredRuntimePresentationRefresh();
    }
    return false;
  }
  const split_tabs::SplitTabData* split_data =
      tab_strip_model_->GetSplitData(split_id);
  if (!split_data || divider_index >= split_data->ListTabs().size() - 1u ||
      !split_tabs::SplitTabVisualData::IsValidRatio(ratio)) {
    if (done_resizing) {
      sidebar_split_resize_active_ = false;
      MaybeScheduleDeferredRuntimePresentationRefresh();
    }
    return false;
  }

  // TabStripModel notifies observers synchronously. Hold the rebuild guard for
  // both intermediate and final writes, then schedule the final presentation
  // only after ResizeArea has returned from its captured mouse event.
  if (!done_resizing) {
    sidebar_split_resize_active_ = true;
  }
  sidebar_split_resize_update_in_progress_ = true;
  tab_strip_model_->UpdateSplitRatio(split_id, divider_index, ratio,
                                     /*is_intermediate=*/!done_resizing);
  sidebar_split_resize_update_in_progress_ = false;
  if (done_resizing) {
    sidebar_split_resize_active_ = false;
    if (tree_view_) {
      tree_view_->OnSplitGroupsChanged();
    }
    MaybeScheduleDeferredRuntimePresentationRefresh();
    ScheduleRuntimePresentationRefresh();
  }
  return true;
}

}  // namespace ahoi::sidebar
