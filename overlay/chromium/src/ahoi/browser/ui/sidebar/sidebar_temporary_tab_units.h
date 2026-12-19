// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_UNITS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_UNITS_H_

#include <optional>
#include <set>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_order.h"
#include "base/uuid.h"

class BrowserWindowInterface;
class TabStripModel;

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace views {
class View;
}  // namespace views

namespace ahoi {
class SessionBridge;
}  // namespace ahoi

namespace ahoi::sidebar {

// Collects live temporary row units from the currently rendered children of
// `container` (ignoring remote rows), recording both durable node IDs and
// process-local runtime handles and expanding each unit's strip span to full
// split and native tab-group boundaries.
std::vector<LiveTemporaryRowUnit> CollectLiveTemporaryRowUnitsFromContainer(
    views::View* container,
    SessionBridge* session_bridge,
    TabStripModel* tab_strip_model);

// Collects authoritative live temporary row units directly from `tab_strip_model`
// for `workspace`, mirroring RefreshRuntimePresentation's visibility, mixed
// split, and native tab-group rules so remote-tab insertion never reads stale or
// search-filtered sidebar views.
std::vector<LiveTemporaryRowUnit> CollectLiveTemporaryRowUnitsFromTabStrip(
    TabStripModel* tab_strip_model,
    SessionBridge* session_bridge,
    BrowserWindowInterface* browser,
    const std::set<tabs::TabInterface*>& tree_parented_tabs,
    const std::optional<base::Uuid>& workspace);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_UNITS_H_
