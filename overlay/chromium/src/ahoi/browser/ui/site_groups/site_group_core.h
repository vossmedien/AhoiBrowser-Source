// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CORE_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CORE_H_

// SITEGROUPS rule model and planner core (handoffs/site-groups-20261017/
// FEATURE-CONTRACT.md). Standard library only: URL parsing, IDN conversion and
// the Public Suffix List stay in the Chromium layer (site_group_rules.h,
// site_group_planner.h), which feeds canonical hosts and a registrable-domain
// function in. tools/site_groups/planner_smoke builds this file without
// Chromium against fixtures/site-groups/matching-cases.json; the executable
// reference semantics are tools/site_groups/check_fixtures.py.

#include <compare>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ahoi::site_groups {

inline constexpr int kSettingsVersion = 1;
inline constexpr int kThresholdOff = 0;
inline constexpr int kMinThreshold = 2;
inline constexpr int kMaxThreshold = 10;
inline constexpr std::size_t kMaxRules = 100;
inline constexpr std::size_t kMaxDomainsPerRule = 50;
inline constexpr std::size_t kMaxSpacesPerRule = 100;
inline constexpr std::size_t kMaxNameLength = 80;
inline constexpr std::string_view kBaseRuleIdPrefix = "base-";
inline constexpr std::string_view kAutoGroupKeyPrefix = "auto:";

enum class RuleKind { kSite, kCollection };
enum class RuleOrigin { kBase, kUser };

// One entry of schemas/site-groups.schema.json "rules". Domains are canonical
// (IsCanonicalDomain); `spaces` empty means every space.
struct SiteGroupRule {
  std::string id;
  RuleKind kind = RuleKind::kSite;
  std::string name;
  std::vector<std::string> domains;
  std::string color;
  std::vector<std::string> spaces;
  bool enabled = true;
  RuleOrigin origin = RuleOrigin::kUser;

  bool operator==(const SiteGroupRule&) const = default;
};

struct SiteGroupSettings {
  int threshold = kThresholdOff;
  std::vector<SiteGroupRule> rules;

  bool operator==(const SiteGroupSettings&) const = default;
};

// Decision D4 shipping state: YouTube, Reddit, Wikipedia, X/Twitter and the
// collection "KI", all enabled, in this order.
std::vector<SiteGroupRule> BaseRules();
// Fresh profile: base set, threshold off (D1).
SiteGroupSettings DefaultSettings();
// SG-S2 "Basis-Set wiederherstellen": base rules return to the D4 state in
// front of the user's rules, which keep their relative order.
SiteGroupSettings RestoreBaseSet(const SiteGroupSettings& settings);

// Schema patterns.
bool IsDnsLabel(std::string_view label);
bool IsCanonicalDomain(std::string_view domain);
bool IsRuleId(std::string_view id);
bool IsSpaceId(std::string_view id);
bool IsPaletteColor(std::string_view color);
bool IsValidThreshold(int threshold);

// Every schema and SG-M3 violation of `settings`; empty when valid.
std::vector<std::string> ValidateSettings(const SiteGroupSettings& settings);

// True when `host` equals `domain` or is a subdomain on a label boundary.
bool DomainMatches(std::string_view host, std::string_view domain);

// The enabled rule for `host` in `space_id`: most specific domain (most
// labels) wins, then origin user before base, then rule order. `host` is a
// canonical groupable host (HostForUrl); nullptr when nothing matches.
const SiteGroupRule* MatchRule(std::string_view host,
                               std::string_view space_id,
                               const std::vector<SiteGroupRule>& rules);

// SG-M3: the rule of `origin` that already owns `domain`, else nullptr. A user
// rule may shadow a base rule with the same domain.
const SiteGroupRule* FindConflict(std::string_view domain,
                                  RuleOrigin origin,
                                  const std::vector<SiteGroupRule>& rules);

// Registrable domain (eTLD+1, private registries included) of a canonical
// host, or an empty string for IP literals and unknown registries. A plain
// function pointer keeps the core free of Chromium callbacks.
using RegistrableDomainFunction = std::string (*)(std::string_view host);

// One open tab of a window in strip order. The controller fills it.
struct PlannerTab {
  std::string space_id;
  // Storage partition of the tab; empty is the space's default partition.
  // Group identity is (space, partition, rule) (assumption A6).
  std::string partition;
  // Canonical groupable host; nullopt for non-http(s) and internal pages.
  std::optional<std::string> host;
  // False for tabs the feature never touches: saved/tree-parented tabs, tabs
  // in folders or user tab groups, private windows (A2, A4, SG-X2). They are
  // left out of the plan entirely.
  bool eligible = true;
  // SG-O3: the user dragged the tab out of its group; it stays ungrouped and
  // does not count toward a threshold until the controller clears the mark.
  bool exempt = false;
};

// An automatic group that exists before this planning pass (SG-T3).
struct AutoGroupId {
  std::string space_id;
  std::string partition;
  std::string domain;

  auto operator<=>(const AutoGroupId&) const = default;
};

struct PlannedGroup {
  // Rule id, or "auto:<registrable domain>" for a threshold group.
  std::string key;
  std::string partition;
  // Indices into the planner input, ascending (SG-O2).
  std::vector<std::size_t> tabs;

  bool operator==(const PlannedGroup&) const = default;
};

struct SpacePlan {
  std::string space_id;
  // Rule groups in rule order, then threshold groups by first tab (SG-O1).
  std::vector<PlannedGroup> groups;
  // Eligible tabs outside every group, ascending.
  std::vector<std::size_t> ungrouped;

  bool operator==(const SpacePlan&) const = default;
};

// Target groups per space, spaces in order of their first eligible tab.
// `threshold` 0 dissolves every automatic group (SG-O4); otherwise a domain
// group forms from `threshold` tabs and an existing one persists while at
// least two remain (SG-T3). `registrable_domain` may be null, which disables
// threshold groups.
std::vector<SpacePlan> PlanGroups(const std::vector<PlannerTab>& tabs,
                                  const std::vector<SiteGroupRule>& rules,
                                  int threshold,
                                  const std::vector<AutoGroupId>& existing_auto,
                                  RegistrableDomainFunction registrable_domain);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_CORE_H_
