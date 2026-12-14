// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_SPLIT_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_SPLIT_ACTIONS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/control/control_types.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"

namespace ahoi {

class SessionBridge;

}  // namespace ahoi

namespace ahoi::control {

// WP-05: the `split.*` actions of the Ahoi control surface (AC-24 … AC-27).
//
// This layer is deliberately thin. `TabStripModel` stays authoritative for
// membership, layout and ratios, `split_tabs::SplitTabData` answers questions
// about one group, and `MultiContentsView` remains a read-only presentation
// consumer that nothing here writes. No action simulates UI: there are no
// drags, menu commands or synthesized focus events.
//
// Contract (schemas/control-tools.json):
//  * Parameter and result names are camelCase exactly as published there.
//  * Tab IDs are the ones `tab.list` publishes, resolved and produced through
//    `tab_actions` so both halves cannot drift apart. A split ID is
//    `split_tabs::SplitTabId::ToString()`, the same form `tab.list` reports in
//    `splitId`. Both are runtime identities: after a restart the same page has
//    a new tab ID, so a stale ID is `not_found`, never a silent re-bind.
//  * Results carry `ok` plus the documented fields. Handlers never set
//    `revision`; ControlServer stamps it for every mutating method.
//  * `split_limit` is missing from the schema's `errorCodes` (documented gap 3
//    in docs/CONTROL.md) but exists in the protocol catalog as
//    `ErrorCode::kSplitLimit`, because AC-27 requires it for a fifth pane. The
//    pane limit itself is absent from the schema too (gap 5); it is
//    `split_tabs::SplitTabVisualData::kMaxPanes`, the limit the model enforces.
//
// BUILD: the owning source_set needs `//base`, `//components/split_tabs`,
// `//components/tabs:public`, `//chrome/browser/ui/tabs:tab_strip`,
// `//chrome/browser/ui/browser_window`, `//ahoi/browser/session` and
// `//ahoi/browser/control:control_protocol`.

// Stable method names, so the registry and the actions cannot drift apart.
inline constexpr char kSplitCreateMethod[] = "split.create";
inline constexpr char kSplitAddMethod[] = "split.add";
inline constexpr char kSplitLayoutMethod[] = "split.layout";
inline constexpr char kSplitRatioMethod[] = "split.ratio";
inline constexpr char kSplitFocusMethod[] = "split.focus";
inline constexpr char kSplitDissolveMethod[] = "split.dissolve";

// Canonical wire form of a split group. Matches `splitId` in `tab.list`.
std::string SplitIdToString(const split_tabs::SplitTabId& split_id);
// Parses a split ID; nullopt for malformed or zero tokens.
std::optional<split_tabs::SplitTabId> SplitIdFromString(
    std::string_view split_id);

// Maps the published `layout` values (`side_by_side`, `stacked`) onto the
// model's orientation. Every other string is invalid_params.
std::optional<split_tabs::SplitTabLayout> SplitLayoutFromName(
    std::string_view name);

// A split with `pane_count` panes exposes `pane_count - 1` dividers: index 0
// is the primary axis, the remaining indices share the cross axis. The bound
// also stays below the `UpdateSplitRatio` precondition of kMaxPanes - 1.
bool IsValidDividerIndex(size_t pane_count, size_t divider_index);

// One split as the actions need it: identity, visual state and ordered
// members. `member_tab_ids` is pane order, i.e. tab-strip order inside the
// group, which is what `ReverseTabsInSplit` and the pane shortcuts use.
struct SplitSnapshot {
  split_tabs::SplitTabId id;
  split_tabs::SplitTabVisualData visual_data;
  std::vector<std::string> member_tab_ids;
};

// The seam between the actions and one browser window's tab strip. It exists
// so the acceptance rules (pane limit, error precedence, "no state change on
// failure") are testable without a Browser; the production implementation is a
// direct translation onto TabStripModel.
class SplitActionTarget {
 public:
  virtual ~SplitActionTarget() = default;

  // Strip position of `tab_id`, or nullopt when no open tab has that ID.
  virtual std::optional<int> IndexOfTab(std::string_view tab_id) const = 0;
  // The split `tab_id` currently belongs to, if any.
  virtual std::optional<split_tabs::SplitTabId> SplitForTab(
      std::string_view tab_id) const = 0;
  // Complete state of one split, or nullopt when it does not exist.
  virtual std::optional<SplitSnapshot> SnapshotSplit(
      const split_tabs::SplitTabId& split_id) const = 0;

  // Mutators. All of them are no-ops for an unknown split, and each is a single
  // TabStripModel call so a rejected request cannot leave a half-built group.
  virtual std::optional<split_tabs::SplitTabId> CreateSplit(
      std::string_view first_tab_id,
      std::string_view second_tab_id,
      const split_tabs::SplitTabVisualData& visual_data) = 0;
  virtual std::optional<split_tabs::SplitTabId> AddToSplit(
      const split_tabs::SplitTabId& split_id,
      std::string_view tab_id) = 0;
  virtual void SetLayout(const split_tabs::SplitTabId& split_id,
                         split_tabs::SplitTabLayout layout) = 0;
  virtual void SetRatio(const split_tabs::SplitTabId& split_id,
                        size_t divider_index,
                        double ratio) = 0;
  virtual void Reverse(const split_tabs::SplitTabId& split_id) = 0;
  virtual void ActivatePane(const split_tabs::SplitTabId& split_id,
                            size_t pane_index) = 0;
  virtual void Dissolve(const split_tabs::SplitTabId& split_id) = 0;
};

// One action per `split.*` method. Every parameter is validated before the
// first mutation, so a rejected call leaves the browser unchanged.
ControlResult SplitCreate(const ControlParams& params,
                          SplitActionTarget& target);
ControlResult SplitAdd(const ControlParams& params, SplitActionTarget& target);
ControlResult SplitLayout(const ControlParams& params,
                          SplitActionTarget& target);
ControlResult SplitRatio(const ControlParams& params,
                         SplitActionTarget& target);
ControlResult SplitFocus(const ControlParams& params,
                         SplitActionTarget& target);
ControlResult SplitDissolve(const ControlParams& params,
                            SplitActionTarget& target);

// Registry entry point: resolves the browser window that owns the referenced
// tab or split and runs `method`. Bind one MethodSpec per method name to
// `base::BindRepeating(&RunSplitMethod, kSplitCreateMethod)`. Unknown method
// names answer `method_not_found`; an ID no open window owns answers
// `not_found`; a profile without a session bridge answers `internal`.
ControlResult RunSplitMethod(std::string_view method,
                             SessionBridge* bridge,
                             const ControlParams& params);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_SPLIT_ACTIONS_H_
