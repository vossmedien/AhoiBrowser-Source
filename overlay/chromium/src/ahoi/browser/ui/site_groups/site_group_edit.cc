// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_edit.h"

#include <algorithm>
#include <array>
#include <utility>

#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "base/hash/hash.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"

namespace ahoi::site_groups {
namespace {

std::vector<SiteGroupRule>::iterator Find(SiteGroupSettings& settings,
                                          std::string_view id) {
  return std::ranges::find(settings.rules, id, &SiteGroupRule::id);
}

std::string DomainError(DomainInputError error) {
  switch (error) {
    case DomainInputError::kEmpty:
      return "domainEmpty";
    case DomainInputError::kPath:
      return "domainPath";
    case DomainInputError::kScheme:
    case DomainInputError::kInvalid:
    case DomainInputError::kIpLiteral:
    case DomainInputError::kSingleLabel:
      return "domainInvalid";
  }
}

// Applies the typed values to `rule`; the caller stores the result.
std::string Apply(const RuleChange& change,
                  const SiteGroupSettings& settings,
                  SiteGroupRule& rule) {
  if (change.domains) {
    std::vector<std::string> domains;
    for (const std::string& typed : *change.domains) {
      if (base::TrimWhitespaceASCII(typed, base::TRIM_ALL).empty()) {
        continue;
      }
      const auto domain = NormalizeRuleDomain(typed);
      if (!domain.has_value()) {
        return DomainError(domain.error());
      }
      const SiteGroupRule* const owner =
          FindConflict(*domain, rule.origin, settings.rules);
      if (owner && owner->id != rule.id) {
        return "domainTaken";
      }
      if (!std::ranges::contains(domains, *domain)) {
        domains.push_back(*domain);
      }
    }
    if (domains.empty()) {
      return "domainEmpty";
    }
    rule.kind = domains.size() > 1 ? RuleKind::kCollection : RuleKind::kSite;
    rule.domains = std::move(domains);
  }
  if (change.name) {
    const std::string name(
        base::TrimWhitespaceASCII(*change.name, base::TRIM_ALL));
    if (name.empty()) {
      return "nameEmpty";
    }
    if (name.size() > kMaxNameLength) {
      return "nameTooLong";
    }
    rule.name = name;
  }
  if (change.color) {
    rule.color = *change.color;
  }
  if (change.spaces) {
    rule.spaces = *change.spaces;
  }
  if (change.enabled) {
    rule.enabled = *change.enabled;
  }
  return std::string();
}

std::string Store(SiteGroupSettings next, SiteGroupSettings& settings) {
  if (next.rules.size() > kMaxRules) {
    return "tooManyRules";
  }
  if (!ValidateSettings(next).empty()) {
    return "invalidRequest";
  }
  settings = std::move(next);
  return std::string();
}

}  // namespace

RuleChange::RuleChange() = default;
RuleChange::RuleChange(const RuleChange&) = default;
RuleChange& RuleChange::operator=(const RuleChange&) = default;
RuleChange::~RuleChange() = default;

std::string AddRule(SiteGroupSettings& settings,
                    const RuleChange& change,
                    std::string* id) {
  SiteGroupRule rule;
  rule.id = base::StrCat(
      {"user-", base::Uuid::GenerateRandomV4().AsLowercaseString()});
  RuleChange typed = change;
  if (typed.name &&
      base::TrimWhitespaceASCII(*typed.name, base::TRIM_ALL).empty()) {
    typed.name.reset();
  }
  if (!typed.domains) {
    return "domainEmpty";
  }
  if (std::string error = Apply(typed, settings, rule); !error.empty()) {
    return error;
  }
  if (rule.name.empty()) {
    rule.name = rule.domains.front().substr(0, kMaxNameLength);
  }
  if (rule.color.empty()) {
    rule.color = ColorForKey(rule.domains.front());
  }
  const std::string new_id = rule.id;
  SiteGroupSettings next = settings;
  next.rules.push_back(std::move(rule));
  std::string error = Store(std::move(next), settings);
  if (error.empty() && id) {
    *id = new_id;
  }
  return error;
}

std::string UpdateRule(SiteGroupSettings& settings,
                       std::string_view id,
                       const RuleChange& change) {
  SiteGroupSettings next = settings;
  const auto rule = Find(next, id);
  if (rule == next.rules.end()) {
    return "unknownRule";
  }
  if (std::string error = Apply(change, settings, *rule); !error.empty()) {
    return error;
  }
  return Store(std::move(next), settings);
}

std::string MoveDomainToRule(SiteGroupSettings& settings,
                             std::string_view id,
                             std::string_view domain) {
  const auto normalized = NormalizeRuleDomain(domain);
  if (!normalized.has_value()) {
    return DomainError(normalized.error());
  }
  SiteGroupSettings next = settings;
  const auto target = Find(next, id);
  if (target == next.rules.end()) {
    return "unknownRule";
  }
  const RuleOrigin origin = target->origin;
  for (SiteGroupRule& rule : next.rules) {
    if (rule.id != id && rule.origin == origin) {
      std::erase(rule.domains, *normalized);
    }
  }
  if (!std::ranges::contains(target->domains, *normalized)) {
    target->domains.push_back(*normalized);
  }
  target->enabled = true;
  if (target->domains.size() > 1) {
    target->kind = RuleKind::kCollection;
  }
  std::erase_if(next.rules,
                [](const SiteGroupRule& rule) { return rule.domains.empty(); });
  return Store(std::move(next), settings);
}

std::string RemoveRule(SiteGroupSettings& settings, std::string_view id) {
  const auto rule = Find(settings, id);
  if (rule == settings.rules.end()) {
    return "unknownRule";
  }
  if (rule->origin == RuleOrigin::kBase) {
    rule->enabled = false;
  } else {
    settings.rules.erase(rule);
  }
  return std::string();
}

std::string MoveRule(SiteGroupSettings& settings,
                     std::string_view id,
                     int delta) {
  const auto rule = Find(settings, id);
  if (rule == settings.rules.end()) {
    return "unknownRule";
  }
  const auto index = rule - settings.rules.begin();
  const auto target = index + delta;
  if (target < 0 ||
      target >= static_cast<std::ptrdiff_t>(settings.rules.size())) {
    return "invalidRequest";
  }
  std::swap(*rule, settings.rules[static_cast<std::size_t>(target)]);
  return std::string();
}

std::string ColorForKey(std::string_view key) {
  // Grey reads as "no color", so it stays a choice of the user.
  static constexpr auto kColors = std::to_array<std::string_view>(
      {"blue", "red", "yellow", "green", "pink", "purple", "cyan", "orange"});
  return std::string(kColors[base::PersistentHash(key) % kColors.size()]);
}

}  // namespace ahoi::site_groups
