// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_core.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace ahoi::site_groups {

namespace {

constexpr std::array<std::string_view, 9> kPaletteColors = {
    "grey", "blue", "red", "yellow", "green",
    "pink", "purple", "cyan", "orange"};

bool IsLowerAlnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

bool IsLowerHex(char c) {
  return (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9');
}

std::vector<std::string_view> SplitLabels(std::string_view host) {
  std::vector<std::string_view> labels;
  std::size_t start = 0;
  while (true) {
    const std::size_t dot = host.find('.', start);
    labels.push_back(host.substr(start, dot - start));
    if (dot == std::string_view::npos) {
      return labels;
    }
    start = dot + 1;
  }
}

std::size_t LabelCount(std::string_view domain) {
  return static_cast<std::size_t>(std::count(domain.begin(), domain.end(), '.')) +
         1;
}

// Schema TLD alternative: [a-z]{2,63} or xn--[a-z0-9-]{1,59}.
bool IsTopLabel(std::string_view label) {
  if (label.starts_with("xn--")) {
    const std::string_view rest = label.substr(4);
    return !rest.empty() && rest.size() <= 59 &&
           std::all_of(rest.begin(), rest.end(),
                       [](char c) { return IsLowerAlnum(c) || c == '-'; });
  }
  return label.size() >= 2 && label.size() <= 63 &&
         std::all_of(label.begin(), label.end(),
                     [](char c) { return c >= 'a' && c <= 'z'; });
}

// Code points of a UTF-8 string, as JSON Schema counts string length.
std::size_t CodePointCount(std::string_view text) {
  return static_cast<std::size_t>(std::count_if(
      text.begin(), text.end(),
      [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

SiteGroupRule MakeBaseRule(std::string id,
                           RuleKind kind,
                           std::string name,
                           std::vector<std::string> domains,
                           std::string color) {
  SiteGroupRule rule;
  rule.id = std::move(id);
  rule.kind = kind;
  rule.name = std::move(name);
  rule.domains = std::move(domains);
  rule.color = std::move(color);
  rule.enabled = true;
  rule.origin = RuleOrigin::kBase;
  return rule;
}

void ValidateRule(const SiteGroupRule& rule, std::vector<std::string>& errors) {
  const std::string& id = rule.id;
  if (!IsRuleId(id)) {
    errors.push_back("rule id '" + id + "' is invalid");
  }
  if ((rule.origin == RuleOrigin::kBase) != id.starts_with(kBaseRuleIdPrefix)) {
    errors.push_back(id + ": origin/prefix mismatch");
  }
  const std::size_t name_length = CodePointCount(rule.name);
  if (name_length < 1 || name_length > kMaxNameLength) {
    errors.push_back(id + ": name length");
  }
  if (rule.domains.empty() || rule.domains.size() > kMaxDomainsPerRule) {
    errors.push_back(id + ": domain count");
  }
  std::set<std::string_view> domains;
  for (const std::string& domain : rule.domains) {
    if (!IsCanonicalDomain(domain)) {
      errors.push_back(id + ": domain '" + domain + "' not canonical");
    }
    if (!domains.insert(domain).second) {
      errors.push_back(id + ": duplicate domain " + domain);
    }
  }
  if (!IsPaletteColor(rule.color)) {
    errors.push_back(id + ": unknown color '" + rule.color + "'");
  }
  if (rule.spaces.size() > kMaxSpacesPerRule) {
    errors.push_back(id + ": space count");
  }
  std::set<std::string_view> spaces;
  for (const std::string& space : rule.spaces) {
    if (!IsSpaceId(space) || !spaces.insert(space).second) {
      errors.push_back(id + ": invalid or duplicate space " + space);
    }
  }
}

// Linear lookup; a space holds at most kMaxRules rule groups per partition.
struct GroupWork {
  PlannedGroup group;
  std::size_t rule_order = 0;
  std::string domain;
};

GroupWork& FindOrAddGroup(std::vector<GroupWork>& groups,
                          std::string_view key,
                          std::string_view partition) {
  for (GroupWork& work : groups) {
    if (work.group.key == key && work.group.partition == partition) {
      return work;
    }
  }
  GroupWork& work = groups.emplace_back();
  work.group.key = std::string(key);
  work.group.partition = std::string(partition);
  return work;
}

struct SpaceWork {
  std::string space_id;
  std::vector<GroupWork> rule_groups;
  std::vector<GroupWork> auto_groups;
  std::vector<std::size_t> ungrouped;
};

}  // namespace

std::vector<SiteGroupRule> BaseRules() {
  std::vector<SiteGroupRule> rules;
  rules.push_back(MakeBaseRule("base-youtube", RuleKind::kSite, "YouTube",
                               {"youtube.com"}, "red"));
  rules.push_back(MakeBaseRule("base-reddit", RuleKind::kSite, "Reddit",
                               {"reddit.com"}, "orange"));
  rules.push_back(MakeBaseRule("base-wikipedia", RuleKind::kSite, "Wikipedia",
                               {"wikipedia.org"}, "grey"));
  rules.push_back(MakeBaseRule("base-x", RuleKind::kSite, "X",
                               {"x.com", "twitter.com"}, "blue"));
  rules.push_back(
      MakeBaseRule("base-ki", RuleKind::kCollection, "KI",
                   {"chatgpt.com", "claude.ai", "gemini.google.com"}, "purple"));
  return rules;
}

SiteGroupSettings DefaultSettings() {
  SiteGroupSettings settings;
  settings.threshold = kThresholdOff;
  settings.rules = BaseRules();
  return settings;
}

SiteGroupSettings RestoreBaseSet(const SiteGroupSettings& settings) {
  SiteGroupSettings restored;
  restored.threshold = settings.threshold;
  restored.rules = BaseRules();
  for (const SiteGroupRule& rule : settings.rules) {
    if (rule.origin == RuleOrigin::kUser) {
      restored.rules.push_back(rule);
    }
  }
  return restored;
}

bool IsDnsLabel(std::string_view label) {
  return !label.empty() && label.size() <= 63 && IsLowerAlnum(label.front()) &&
         IsLowerAlnum(label.back()) &&
         std::all_of(label.begin(), label.end(),
                     [](char c) { return IsLowerAlnum(c) || c == '-'; });
}

bool IsCanonicalDomain(std::string_view domain) {
  if (domain.size() < 3 || domain.size() > 253) {
    return false;
  }
  const std::vector<std::string_view> labels = SplitLabels(domain);
  if (labels.size() < 2 || !IsTopLabel(labels.back())) {
    return false;
  }
  return std::all_of(labels.begin(), labels.end() - 1, IsDnsLabel);
}

bool IsRuleId(std::string_view id) {
  return !id.empty() && id.size() <= 64 && IsLowerAlnum(id.front()) &&
         std::all_of(id.begin(), id.end(),
                     [](char c) { return IsLowerAlnum(c) || c == '-'; });
}

bool IsSpaceId(std::string_view id) {
  if (id.size() != 36) {
    return false;
  }
  for (std::size_t i = 0; i < id.size(); ++i) {
    const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? id[i] != '-' : !IsLowerHex(id[i])) {
      return false;
    }
  }
  return true;
}

bool IsPaletteColor(std::string_view color) {
  return std::find(kPaletteColors.begin(), kPaletteColors.end(), color) !=
         kPaletteColors.end();
}

bool IsValidThreshold(int threshold) {
  return threshold == kThresholdOff ||
         (threshold >= kMinThreshold && threshold <= kMaxThreshold);
}

std::vector<std::string> ValidateSettings(const SiteGroupSettings& settings) {
  std::vector<std::string> errors;
  if (!IsValidThreshold(settings.threshold)) {
    errors.push_back("threshold must be 0 or 2-10");
  }
  if (settings.rules.size() > kMaxRules) {
    errors.push_back("too many rules");
  }
  std::set<std::string_view> ids;
  std::map<std::pair<RuleOrigin, std::string_view>, std::string_view> owners;
  for (const SiteGroupRule& rule : settings.rules) {
    ValidateRule(rule, errors);
    if (!ids.insert(rule.id).second) {
      errors.push_back("duplicate rule id " + rule.id);
    }
    for (const std::string& domain : rule.domains) {
      const auto [owner, inserted] =
          owners.try_emplace({rule.origin, domain}, rule.id);
      if (!inserted && owner->second != rule.id) {
        errors.push_back(domain + " in " + std::string(owner->second) +
                         " and " + rule.id + " (SG-M3)");
      }
    }
  }
  return errors;
}

bool DomainMatches(std::string_view host, std::string_view domain) {
  if (host == domain) {
    return true;
  }
  return host.size() > domain.size() && host.ends_with(domain) &&
         host[host.size() - domain.size() - 1] == '.';
}

const SiteGroupRule* MatchRule(std::string_view host,
                               std::string_view space_id,
                               const std::vector<SiteGroupRule>& rules) {
  const SiteGroupRule* best = nullptr;
  std::tuple<std::size_t, int, std::ptrdiff_t> best_key;
  for (std::size_t order = 0; order < rules.size(); ++order) {
    const SiteGroupRule& rule = rules[order];
    if (!rule.enabled) {
      continue;
    }
    if (!rule.spaces.empty() &&
        std::find(rule.spaces.begin(), rule.spaces.end(), space_id) ==
            rule.spaces.end()) {
      continue;
    }
    for (const std::string& domain : rule.domains) {
      if (!DomainMatches(host, domain)) {
        continue;
      }
      const auto key = std::make_tuple(
          LabelCount(domain), rule.origin == RuleOrigin::kUser ? 1 : 0,
          -static_cast<std::ptrdiff_t>(order));
      if (!best || key > best_key) {
        best = &rule;
        best_key = key;
      }
    }
  }
  return best;
}

const SiteGroupRule* FindConflict(std::string_view domain,
                                  RuleOrigin origin,
                                  const std::vector<SiteGroupRule>& rules) {
  for (const SiteGroupRule& rule : rules) {
    if (rule.origin == origin &&
        std::find(rule.domains.begin(), rule.domains.end(), domain) !=
            rule.domains.end()) {
      return &rule;
    }
  }
  return nullptr;
}

std::vector<SpacePlan> PlanGroups(const std::vector<PlannerTab>& tabs,
                                  const std::vector<SiteGroupRule>& rules,
                                  int threshold,
                                  const std::vector<AutoGroupId>& existing_auto,
                                  RegistrableDomainFunction registrable_domain) {
  std::vector<SpaceWork> spaces;
  const bool auto_enabled = threshold != kThresholdOff && registrable_domain;
  for (std::size_t index = 0; index < tabs.size(); ++index) {
    const PlannerTab& tab = tabs[index];
    if (!tab.eligible) {
      continue;
    }
    auto space_it = std::find_if(
        spaces.begin(), spaces.end(),
        [&](const SpaceWork& work) { return work.space_id == tab.space_id; });
    if (space_it == spaces.end()) {
      spaces.push_back(SpaceWork{.space_id = tab.space_id});
      space_it = spaces.end() - 1;
    }
    SpaceWork& space = *space_it;
    if (tab.exempt || !tab.host) {
      space.ungrouped.push_back(index);
      continue;
    }
    if (const SiteGroupRule* rule = MatchRule(*tab.host, tab.space_id, rules)) {
      GroupWork& work = FindOrAddGroup(space.rule_groups, rule->id, tab.partition);
      work.rule_order = static_cast<std::size_t>(rule - rules.data());
      work.group.tabs.push_back(index);
      continue;
    }
    const std::string domain =
        auto_enabled ? registrable_domain(*tab.host) : std::string();
    if (domain.empty()) {
      space.ungrouped.push_back(index);
      continue;
    }
    GroupWork& work =
        FindOrAddGroup(space.auto_groups,
                       std::string(kAutoGroupKeyPrefix) + domain, tab.partition);
    work.domain = domain;
    work.group.tabs.push_back(index);
  }

  const std::set<AutoGroupId> previous(existing_auto.begin(),
                                       existing_auto.end());
  std::vector<SpacePlan> plans;
  for (SpaceWork& space : spaces) {
    SpacePlan& plan = plans.emplace_back();
    plan.space_id = space.space_id;
    std::stable_sort(space.rule_groups.begin(), space.rule_groups.end(),
                     [](const GroupWork& a, const GroupWork& b) {
                       return std::tie(a.rule_order, a.group.tabs.front()) <
                              std::tie(b.rule_order, b.group.tabs.front());
                     });
    for (GroupWork& work : space.rule_groups) {
      plan.groups.push_back(std::move(work.group));
    }
    std::vector<PlannedGroup> auto_groups;
    for (GroupWork& work : space.auto_groups) {
      const std::size_t size = work.group.tabs.size();
      const bool keeps =
          size >= 2 && previous.contains(AutoGroupId{
                           space.space_id, work.group.partition, work.domain});
      if (size >= static_cast<std::size_t>(threshold) || keeps) {
        auto_groups.push_back(std::move(work.group));
      } else {
        space.ungrouped.insert(space.ungrouped.end(), work.group.tabs.begin(),
                               work.group.tabs.end());
      }
    }
    std::sort(auto_groups.begin(), auto_groups.end(),
              [](const PlannedGroup& a, const PlannedGroup& b) {
                return a.tabs.front() < b.tabs.front();
              });
    for (PlannedGroup& group : auto_groups) {
      plan.groups.push_back(std::move(group));
    }
    std::sort(space.ungrouped.begin(), space.ungrouped.end());
    plan.ungrouped = std::move(space.ungrouped);
  }
  return plans;
}

}  // namespace ahoi::site_groups
