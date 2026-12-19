// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_units.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/extensions/tab_group_sidebar_adapter.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/gfx/range/range.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

void ExpandRange(int start_inclusive,
                 int end_inclusive,
                 int* first,
                 int* last) {
  if (start_inclusive < 0 || end_inclusive < start_inclusive) {
    return;
  }
  *first = *first < 0 ? start_inclusive : std::min(*first, start_inclusive);
  *last = *last < 0 ? end_inclusive : std::max(*last, end_inclusive);
}

void ExpandSpanForTab(TabStripModel* tab_strip_model,
                      tabs::TabInterface* tab,
                      int* first,
                      int* last) {
  if (!tab_strip_model || !tab) {
    return;
  }
  const int index = tab_strip_model->GetIndexOfTab(tab);
  if (index >= 0) {
    ExpandRange(index, index, first, last);
  }
  if (const std::optional<split_tabs::SplitTabId> split_id = tab->GetSplit()) {
    if (const split_tabs::SplitTabData* const split_data =
            tab_strip_model->GetSplitData(*split_id)) {
      const gfx::Range range = split_data->GetIndexRange();
      if (range.length() > 0) {
        ExpandRange(static_cast<int>(range.GetMin()),
                    static_cast<int>(range.GetMax()) - 1, first, last);
      }
    }
  }
  if (const std::optional<tab_groups::TabGroupId> group_id = tab->GetGroup();
      group_id && tab_strip_model->group_model() &&
      tab_strip_model->group_model()->ContainsTabGroup(*group_id)) {
    if (const TabGroup* const group =
            tab_strip_model->group_model()->GetTabGroup(*group_id)) {
      const gfx::Range range = group->ListTabs();
      if (range.length() > 0) {
        ExpandRange(static_cast<int>(range.GetMin()),
                    static_cast<int>(range.GetMax()) - 1, first, last);
      }
    }
  }
}

void AddLiveTabToUnit(tabs::TabInterface* tab,
                      SessionBridge* session_bridge,
                      TabStripModel* tab_strip_model,
                      LiveTemporaryRowUnit* unit) {
  if (!tab || !session_bridge || !tab_strip_model || !unit) {
    return;
  }
  const int handle = tab->GetHandle().raw_value();
  const std::optional<base::Uuid> shared_id =
      session_bridge->FindSharedTreeNodeIdForTab(tab);
  const std::optional<base::Uuid> node_id =
      shared_id && shared_id->is_valid() ? shared_id : std::nullopt;
  const auto existing = std::ranges::find_if(
      unit->members, [&](const TemporaryRowOrderEntry& member) {
        return member.runtime_handle == handle ||
               (node_id.has_value() && member.node_id == node_id);
      });
  if (existing == unit->members.end()) {
    unit->members.emplace_back(node_id, handle);
  } else if (node_id.has_value() && !existing->node_id.has_value()) {
    existing->node_id = *node_id;
  }
  unit->pinned = unit->pinned || tab->IsPinned();
  ExpandSpanForTab(tab_strip_model, tab, &unit->first_tab_strip_index,
                   &unit->last_tab_strip_index);
}

void CollectLiveTabsInSubtree(views::View* root,
                              SessionBridge* session_bridge,
                              TabStripModel* tab_strip_model,
                              LiveTemporaryRowUnit* unit) {
  if (!root || !session_bridge || !tab_strip_model || !unit) {
    return;
  }
  if (const base::WeakPtr<tabs::TabInterface> tab = GetOpenTabForView(root)) {
    AddLiveTabToUnit(tab.get(), session_bridge, tab_strip_model, unit);
    return;
  }
  for (views::View* child : root->children()) {
    CollectLiveTabsInSubtree(child, session_bridge, tab_strip_model, unit);
  }
}

}  // namespace

std::vector<LiveTemporaryRowUnit> CollectLiveTemporaryRowUnitsFromContainer(
    views::View* container,
    SessionBridge* session_bridge,
    TabStripModel* tab_strip_model) {
  std::vector<LiveTemporaryRowUnit> units;
  if (!container) {
    return units;
  }
  for (views::View* child : container->children()) {
    if (GetRemoteTabForView(child).has_value()) {
      continue;
    }
    LiveTemporaryRowUnit unit;
    CollectLiveTabsInSubtree(child, session_bridge, tab_strip_model, &unit);
    units.push_back(std::move(unit));
  }
  return units;
}

std::vector<LiveTemporaryRowUnit> CollectLiveTemporaryRowUnitsFromTabStrip(
    TabStripModel* tab_strip_model,
    SessionBridge* session_bridge,
    BrowserWindowInterface* browser,
    const std::set<tabs::TabInterface*>& tree_parented_tabs,
    const std::optional<base::Uuid>& workspace) {
  std::vector<LiveTemporaryRowUnit> units;
  if (!tab_strip_model || !session_bridge) {
    return units;
  }

  auto* const group_adapter =
      browser ? session_bridge->GetTabGroupSidebarAdapter(browser) : nullptr;
  const auto native_groups = group_adapter && workspace
      ? group_adapter->ReadGroups(*workspace)
      : std::vector<extensions::SidebarTabGroup>();
  std::set<tabs::TabInterface*> native_group_members;
  for (const auto& group : native_groups) {
    for (const auto& member : group.members) {
      if (member) {
        native_group_members.insert(member.get());
      }
    }
  }

  const auto is_visible_open_tab = [&](tabs::TabInterface* tab) {
    if (tree_parented_tabs.contains(tab)) {
      return false;
    }
    if (!tab || (session_bridge->FindTreeNodeIdForTab(tab).has_value() &&
                 !native_group_members.contains(tab))) {
      return false;
    }
    const std::optional<base::Uuid> tab_workspace =
        session_bridge->GetWorkspaceForTab(tab);
    return !workspace.has_value() || !tab_workspace.has_value() ||
           workspace == tab_workspace;
  };
  const auto is_visible_workspace_tab = [&](tabs::TabInterface* tab) {
    if (!tab) {
      return false;
    }
    const std::optional<base::Uuid> tab_workspace =
        session_bridge->GetWorkspaceForTab(tab);
    return !workspace.has_value() || !tab_workspace.has_value() ||
           workspace == tab_workspace;
  };

  std::map<tab_groups::TabGroupId, size_t> group_unit_index;
  const auto unit_for_tab =
      [&](tabs::TabInterface* tab) -> LiveTemporaryRowUnit& {
    if (const std::optional<tab_groups::TabGroupId> group_id = tab->GetGroup();
        group_id && native_group_members.contains(tab)) {
      if (const auto existing = group_unit_index.find(*group_id);
          existing != group_unit_index.end()) {
        return units[existing->second];
      }
      group_unit_index.emplace(*group_id, units.size());
    }
    units.emplace_back();
    return units.back();
  };

  std::set<tabs::TabInterface*> visited_tabs;
  std::set<int> visited_handles;
  for (int index = 0; index < tab_strip_model->count(); ++index) {
    tabs::TabInterface* const tab = tab_strip_model->GetTabAtIndex(index);
    if (!is_visible_open_tab(tab)) {
      continue;
    }
    const int tab_handle = tab->GetHandle().raw_value();
    if (visited_tabs.contains(tab) || visited_handles.contains(tab_handle)) {
      continue;
    }

    const split_tabs::SplitTabData* const split_data =
        tab->GetSplit().has_value()
            ? tab_strip_model->GetSplitData(*tab->GetSplit())
            : nullptr;
    if (split_data && split_data->visual_data()) {
      const std::vector<tabs::TabInterface*> split_tabs =
          split_data->ListTabs();
      size_t saved_member_count = 0;
      for (tabs::TabInterface* pane : split_tabs) {
        saved_member_count +=
            session_bridge->FindTreeNodeIdForTab(pane).has_value() ? 1u : 0u;
      }
      const bool all_members_are_visible_temporary =
          split_tabs.size() >= 2 &&
          std::ranges::all_of(split_tabs, is_visible_open_tab);
      const bool is_visible_mixed_split =
          split_tabs.size() >= 2 && saved_member_count > 0 &&
          saved_member_count < split_tabs.size() &&
          std::ranges::all_of(split_tabs, is_visible_workspace_tab);
      if (all_members_are_visible_temporary || is_visible_mixed_split) {
        LiveTemporaryRowUnit& unit = unit_for_tab(tab);
        for (tabs::TabInterface* split_tab : split_tabs) {
          AddLiveTabToUnit(split_tab, session_bridge, tab_strip_model, &unit);
          visited_tabs.insert(split_tab);
          visited_handles.insert(split_tab->GetHandle().raw_value());
        }
        continue;
      }
    }

    visited_tabs.insert(tab);
    visited_handles.insert(tab_handle);
    LiveTemporaryRowUnit& unit = unit_for_tab(tab);
    AddLiveTabToUnit(tab, session_bridge, tab_strip_model, &unit);
  }
  return units;
}

}  // namespace ahoi::sidebar
