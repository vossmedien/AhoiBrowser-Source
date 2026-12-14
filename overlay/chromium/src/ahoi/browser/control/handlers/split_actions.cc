// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/split_actions.h"

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/token.h"
#include "base/values.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"

namespace ahoi::control {

namespace {

ControlResult Fail(ErrorCode code, std::string message) {
  return ControlResult::Error(ErrorCodeToString(code), std::move(message));
}

ControlResult InvalidParams(std::string message) {
  return Fail(ErrorCode::kInvalidParams, std::move(message));
}

ControlResult NotFound(std::string_view kind, std::string_view id) {
  return Fail(ErrorCode::kNotFound, base::StrCat({kind, " not found: ", id}));
}

ControlResult Conflict(std::string message) {
  return Fail(ErrorCode::kConflict, std::move(message));
}

ControlResult Ok() {
  ControlResult result;
  result.ok = true;
  result.value.Set("ok", true);
  return result;
}

// A tab's own window owns its strip. The session bridge may not have tracked a
// tab that was created moments ago, so it is not used for this lookup.
TabStripModel* ModelForTab(tabs::TabInterface* tab) {
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  return window ? window->GetTabStripModel() : nullptr;
}

// The production target: a straight translation of SplitActionTarget onto one
// window's TabStripModel. Every mutator re-checks ContainsSplit because
// TabStripModel::GetSplitData CHECKs on an unknown group; a stale ID from a
// concurrent close must not crash the browser.
class TabStripSplitTarget final : public SplitActionTarget {
 public:
  TabStripSplitTarget(SessionBridge* bridge, TabStripModel* tab_strip_model)
      : bridge_(bridge), tab_strip_model_(tab_strip_model) {}

  TabStripSplitTarget(const TabStripSplitTarget&) = delete;
  TabStripSplitTarget& operator=(const TabStripSplitTarget&) = delete;
  ~TabStripSplitTarget() override = default;

  std::optional<int> IndexOfTab(std::string_view tab_id) const override {
    tabs::TabInterface* tab = FindTab(tab_id);
    if (!tab) {
      return std::nullopt;
    }
    const int index = tab_strip_model_->GetIndexOfTab(tab);
    if (index < 0) {
      return std::nullopt;
    }
    return index;
  }

  std::optional<split_tabs::SplitTabId> SplitForTab(
      std::string_view tab_id) const override {
    tabs::TabInterface* tab = FindTab(tab_id);
    if (!tab) {
      return std::nullopt;
    }
    return tab->GetSplit();
  }

  std::optional<SplitSnapshot> SnapshotSplit(
      const split_tabs::SplitTabId& split_id) const override {
    if (!bridge_ || !tab_strip_model_ ||
        !tab_strip_model_->ContainsSplit(split_id)) {
      return std::nullopt;
    }
    const split_tabs::SplitTabData* data =
        tab_strip_model_->GetSplitData(split_id);
    if (!data || !data->visual_data()) {
      return std::nullopt;
    }
    SplitSnapshot snapshot{.id = split_id, .visual_data = *data->visual_data()};
    for (tabs::TabInterface* tab : data->ListTabs()) {
      if (!tab) {
        return std::nullopt;
      }
      snapshot.member_tab_ids.push_back(
          tab_actions::TabIdForTab(*bridge_, *tab));
    }
    if (snapshot.member_tab_ids.size() < 2u) {
      return std::nullopt;
    }
    return snapshot;
  }

  std::optional<split_tabs::SplitTabId> CreateSplit(
      std::string_view first_tab_id,
      std::string_view second_tab_id,
      const split_tabs::SplitTabVisualData& visual_data) override {
    if (!tab_strip_model_) {
      return std::nullopt;
    }
    const std::optional<int> first = IndexOfTab(first_tab_id);
    const std::optional<int> second = IndexOfTab(second_tab_id);
    if (!first || !second || first == second) {
      return std::nullopt;
    }
    // `AddToNewSplit` reorders the two tabs next to each other. It CHECKs that
    // both are unsplit and distinct, which SplitCreate validated already.
    //
    // No metrics bucket exists for an external control client; the zero-tab
    // split command (patch 0022) reports its programmatic path as
    // kKeyboardShortcut, so the control surface uses the same origin instead of
    // inventing an upstream enum value.
    return tab_strip_model_->AddToNewSplit(
        {*first, *second}, visual_data,
        split_tabs::SplitTabCreatedSource::kKeyboardShortcut);
  }

  std::optional<split_tabs::SplitTabId> AddToSplit(
      const split_tabs::SplitTabId& split_id,
      std::string_view tab_id) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return std::nullopt;
    }
    const std::optional<int> source = IndexOfTab(tab_id);
    if (!source) {
      return std::nullopt;
    }
    const split_tabs::SplitTabData* data =
        tab_strip_model_->GetSplitData(split_id);
    if (!data) {
      return std::nullopt;
    }
    const std::vector<tabs::TabInterface*> members = data->ListTabs();
    if (members.empty() || !members.front()) {
      return std::nullopt;
    }
    const int pivot = tab_strip_model_->GetIndexOfTab(members.front());
    if (pivot < 0) {
      return std::nullopt;
    }
    // The product path for a tab-on-pane drop: it unsplits and re-adds the
    // group, keeps the current orientation and switches to the balanced
    // defaults for the new pane count.
    return tab_strip_model_->CreateOrAddToSplitFromDrop(
        *source, pivot, split_tabs::SplitTabArrangement::kLinear);
  }

  void SetLayout(const split_tabs::SplitTabId& split_id,
                 split_tabs::SplitTabLayout layout) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return;
    }
    tab_strip_model_->UpdateSplitLayout(split_id, layout);
  }

  void SetRatio(const split_tabs::SplitTabId& split_id,
                size_t divider_index,
                double ratio) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return;
    }
    tab_strip_model_->UpdateSplitRatio(split_id, divider_index, ratio,
                                       /*is_intermediate=*/false);
  }

  void Reverse(const split_tabs::SplitTabId& split_id) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return;
    }
    tab_strip_model_->ReverseTabsInSplit(split_id);
  }

  void ActivatePane(const split_tabs::SplitTabId& split_id,
                    size_t pane_index) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return;
    }
    const split_tabs::SplitTabData* data =
        tab_strip_model_->GetSplitData(split_id);
    if (!data) {
      return;
    }
    const std::vector<tabs::TabInterface*> members = data->ListTabs();
    if (pane_index >= members.size() || !members[pane_index]) {
      return;
    }
    // Activating the pane's tab is the same path as Command+Control+1…4: it
    // moves focus without reloading the page and never touches the views.
    tab_strip_model_->ActivateTab(members[pane_index]);
  }

  void Dissolve(const split_tabs::SplitTabId& split_id) override {
    if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
      return;
    }
    // `RemoveSplit` unsplits the group and keeps every tab open (AC-26).
    tab_strip_model_->RemoveSplit(split_id);
  }

 private:
  tabs::TabInterface* FindTab(std::string_view tab_id) const {
    if (!bridge_ || !tab_strip_model_) {
      return nullptr;
    }
    tabs::TabInterface* tab = tab_actions::ResolveTab(bridge_, tab_id);
    if (!tab || tab_strip_model_->GetIndexOfTab(tab) < 0) {
      return nullptr;
    }
    return tab;
  }

  raw_ptr<SessionBridge> bridge_;
  raw_ptr<TabStripModel> tab_strip_model_;
};

TabStripModel* FindTabStripModelForSplitId(
    const split_tabs::SplitTabId& split_id) {
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    if (!window) {
      continue;
    }
    TabStripModel* model = window->GetTabStripModel();
    if (model && model->ContainsSplit(split_id)) {
      return model;
    }
  }
  return nullptr;
}

}  // namespace

std::string SplitIdToString(const split_tabs::SplitTabId& split_id) {
  return split_id.ToString();
}

std::optional<split_tabs::SplitTabId> SplitIdFromString(
    std::string_view split_id) {
  const std::optional<base::Token> token = base::Token::FromString(split_id);
  if (!token || token->is_zero()) {
    return std::nullopt;
  }
  return split_tabs::SplitTabId::FromRawToken(*token);
}

std::optional<split_tabs::SplitTabLayout> SplitLayoutFromName(
    std::string_view name) {
  if (name == "side_by_side") {
    return split_tabs::SplitTabLayout::kSideBySide;
  }
  if (name == "stacked") {
    return split_tabs::SplitTabLayout::kStacked;
  }
  return std::nullopt;
}

bool IsValidDividerIndex(size_t pane_count, size_t divider_index) {
  if (pane_count < 2u ||
      pane_count > split_tabs::SplitTabVisualData::kMaxPanes) {
    return false;
  }
  return divider_index < pane_count - 1u;
}

ControlResult SplitCreate(const ControlParams& params,
                          SplitActionTarget& target) {
  const std::string* first = params.FindString("tabId");
  const std::string* second = params.FindString("secondTabId");
  if (!first || !second) {
    return InvalidParams("split.create requires tabId and secondTabId");
  }
  const std::string* layout_name = params.FindString("layout");
  if (!layout_name) {
    return InvalidParams("split.create requires layout");
  }
  const std::optional<split_tabs::SplitTabLayout> layout =
      SplitLayoutFromName(*layout_name);
  if (!layout) {
    return InvalidParams("layout must be side_by_side or stacked");
  }
  if (*first == *second) {
    return InvalidParams("tabId and secondTabId must name different tabs");
  }
  if (!target.IndexOfTab(*first)) {
    return NotFound("tab", *first);
  }
  if (!target.IndexOfTab(*second)) {
    return NotFound("tab", *second);
  }
  if (target.SplitForTab(*first) || target.SplitForTab(*second)) {
    return Conflict("a tab is already part of a split");
  }

  const std::optional<split_tabs::SplitTabId> split_id =
      target.CreateSplit(*first, *second,
                         split_tabs::SplitTabVisualData(*layout));
  if (!split_id) {
    return Conflict("the split could not be created");
  }
  ControlResult result = Ok();
  result.value.Set("splitId", SplitIdToString(*split_id));
  return result;
}

ControlResult SplitAdd(const ControlParams& params, SplitActionTarget& target) {
  const std::string* split_id_param = params.FindString("splitId");
  const std::string* tab_id = params.FindString("tabId");
  if (!split_id_param || !tab_id) {
    return InvalidParams("split.add requires splitId and tabId");
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  if (!split_id) {
    return NotFound("split", *split_id_param);
  }
  const std::optional<SplitSnapshot> snapshot = target.SnapshotSplit(*split_id);
  if (!snapshot) {
    return NotFound("split", *split_id_param);
  }
  // AC-27: the pane limit is decided before anything else is touched, so a full
  // split answers split_limit and keeps its exact state.
  if (snapshot->member_tab_ids.size() >=
      split_tabs::SplitTabVisualData::kMaxPanes) {
    return Fail(ErrorCode::kSplitLimit,
                base::StrCat({"a split holds at most ",
                              base::NumberToString(
                                  split_tabs::SplitTabVisualData::kMaxPanes),
                              " panes"}));
  }
  if (!target.IndexOfTab(*tab_id)) {
    return NotFound("tab", *tab_id);
  }
  if (target.SplitForTab(*tab_id)) {
    return Conflict("the tab is already part of a split");
  }

  const std::optional<split_tabs::SplitTabId> added =
      target.AddToSplit(*split_id, *tab_id);
  if (!added) {
    return Conflict("the tab could not be added to the split");
  }
  ControlResult result = Ok();
  result.value.Set("splitId", SplitIdToString(*added));
  return result;
}

ControlResult SplitLayout(const ControlParams& params,
                          SplitActionTarget& target) {
  const std::string* split_id_param = params.FindString("splitId");
  if (!split_id_param) {
    return InvalidParams("split.layout requires splitId");
  }
  const std::string* layout_name = params.FindString("layout");
  if (!layout_name) {
    return InvalidParams("split.layout requires layout");
  }
  const std::optional<split_tabs::SplitTabLayout> layout =
      SplitLayoutFromName(*layout_name);
  if (!layout) {
    return InvalidParams("layout must be side_by_side or stacked");
  }
  bool reverse = false;
  if (const base::Value* raw_reverse = params.Find("reverse")) {
    const std::optional<bool> parsed = raw_reverse->GetIfBool();
    if (!parsed) {
      return InvalidParams("reverse must be a boolean");
    }
    reverse = *parsed;
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  if (!split_id) {
    return NotFound("split", *split_id_param);
  }
  if (!target.SnapshotSplit(*split_id)) {
    return NotFound("split", *split_id_param);
  }

  target.SetLayout(*split_id, *layout);
  if (reverse) {
    // Ordering only: reversing never recreates a WebContents.
    target.Reverse(*split_id);
  }
  return Ok();
}

ControlResult SplitRatio(const ControlParams& params,
                         SplitActionTarget& target) {
  const std::string* split_id_param = params.FindString("splitId");
  if (!split_id_param) {
    return InvalidParams("split.ratio requires splitId");
  }
  const std::optional<int> divider = params.FindInt("divider");
  if (!divider || *divider < 0) {
    return InvalidParams("divider must be an integer of at least 0");
  }
  const std::optional<double> ratio = params.FindDouble("ratio");
  if (!ratio || !std::isfinite(*ratio) || *ratio < 0.0 || *ratio > 1.0) {
    return InvalidParams("ratio must be a number between 0 and 1");
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  if (!split_id) {
    return NotFound("split", *split_id_param);
  }
  const std::optional<SplitSnapshot> snapshot = target.SnapshotSplit(*split_id);
  if (!snapshot) {
    return NotFound("split", *split_id_param);
  }
  if (!IsValidDividerIndex(snapshot->member_tab_ids.size(),
                           static_cast<size_t>(*divider))) {
    return InvalidParams("divider does not exist for this split's pane count");
  }

  target.SetRatio(*split_id, static_cast<size_t>(*divider), *ratio);
  return Ok();
}

ControlResult SplitFocus(const ControlParams& params,
                         SplitActionTarget& target) {
  const std::string* split_id_param = params.FindString("splitId");
  if (!split_id_param) {
    return InvalidParams("split.focus requires splitId");
  }
  const std::optional<int> pane_index = params.FindInt("paneIndex");
  if (!pane_index || *pane_index < 0) {
    return InvalidParams("paneIndex must be an integer of at least 0");
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  if (!split_id) {
    return NotFound("split", *split_id_param);
  }
  const std::optional<SplitSnapshot> snapshot = target.SnapshotSplit(*split_id);
  if (!snapshot) {
    return NotFound("split", *split_id_param);
  }
  const size_t pane = static_cast<size_t>(*pane_index);
  if (pane >= snapshot->member_tab_ids.size()) {
    return InvalidParams("paneIndex is outside this split's panes");
  }

  target.ActivatePane(*split_id, pane);
  return Ok();
}

ControlResult SplitDissolve(const ControlParams& params,
                            SplitActionTarget& target) {
  const std::string* split_id_param = params.FindString("splitId");
  if (!split_id_param) {
    return InvalidParams("split.dissolve requires splitId");
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  if (!split_id) {
    return NotFound("split", *split_id_param);
  }
  const std::optional<SplitSnapshot> snapshot = target.SnapshotSplit(*split_id);
  if (!snapshot) {
    return NotFound("split", *split_id_param);
  }

  target.Dissolve(*split_id);

  // AC-26: report every member that is still open, in pane order.
  base::ListValue tab_ids;
  for (const std::string& tab_id : snapshot->member_tab_ids) {
    tab_ids.Append(tab_id);
  }
  ControlResult result = Ok();
  result.value.Set("tabIds", std::move(tab_ids));
  return result;
}

ControlResult RunSplitMethod(std::string_view method,
                             SessionBridge* bridge,
                             const ControlParams& params) {
  if (!bridge) {
    return Fail(ErrorCode::kInternal, "this profile has no session bridge");
  }

  if (method == kSplitCreateMethod) {
    const std::string* first_id = params.FindString("tabId");
    const std::string* second_id = params.FindString("secondTabId");
    if (!first_id || !second_id) {
      return InvalidParams("split.create requires tabId and secondTabId");
    }
    tabs::TabInterface* first = tab_actions::ResolveTab(bridge, *first_id);
    if (!first) {
      return NotFound("tab", *first_id);
    }
    tabs::TabInterface* second = tab_actions::ResolveTab(bridge, *second_id);
    if (!second) {
      return NotFound("tab", *second_id);
    }
    TabStripModel* model = ModelForTab(first);
    if (!model) {
      return Conflict("the tab is not in a tab strip");
    }
    // Chromium's split API is per tab strip, so two tabs in different windows
    // can never share one group.
    if (ModelForTab(second) != model) {
      return Conflict("tabs belong to different windows");
    }
    TabStripSplitTarget target(bridge, model);
    return SplitCreate(params, target);
  }

  if (method != kSplitAddMethod && method != kSplitLayoutMethod &&
      method != kSplitRatioMethod && method != kSplitFocusMethod &&
      method != kSplitDissolveMethod) {
    return Fail(ErrorCode::kMethodNotFound, std::string(method));
  }
  const std::string* split_id_param = params.FindString("splitId");
  if (!split_id_param) {
    return InvalidParams(base::StrCat({method, " requires splitId"}));
  }
  const std::optional<split_tabs::SplitTabId> split_id =
      SplitIdFromString(*split_id_param);
  TabStripModel* model =
      split_id ? FindTabStripModelForSplitId(*split_id) : nullptr;
  if (!model) {
    return NotFound("split", *split_id_param);
  }
  if (method == kSplitAddMethod) {
    const std::string* tab_id = params.FindString("tabId");
    tabs::TabInterface* tab =
        tab_id ? tab_actions::ResolveTab(bridge, *tab_id) : nullptr;
    if (tab && ModelForTab(tab) != model) {
      return Conflict("the tab belongs to a different window");
    }
  }
  TabStripSplitTarget target(bridge, model);
  if (method == kSplitAddMethod) {
    return SplitAdd(params, target);
  }
  if (method == kSplitLayoutMethod) {
    return SplitLayout(params, target);
  }
  if (method == kSplitRatioMethod) {
    return SplitRatio(params, target);
  }
  if (method == kSplitFocusMethod) {
    return SplitFocus(params, target);
  }
  return SplitDissolve(params, target);
}

}  // namespace ahoi::control
