// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Standalone fixture smoke for the Chromium-free SITEGROUPS core. Built and
// run by run.py, which generates fixture_cases.inc from the shared fixture.

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"

namespace {

using namespace ahoi::site_groups;

struct RuleSetEntry {
  std::string name;
  std::vector<SiteGroupRule> rules;
};

struct ConflictCase {
  std::string id;
  std::string rule_set;
  RuleOrigin origin;
  std::string domain;
  std::optional<std::string> expected;
};

struct MatchCase {
  std::string id;
  std::string rule_set;
  std::string space_id;
  std::optional<std::string> host;
  std::optional<std::string> expected;
};

struct ThresholdCase {
  std::string id;
  std::string rule_set;
  int threshold;
  std::vector<PlannerTab> tabs;
  std::vector<AutoGroupId> existing;
  std::vector<SpacePlan> expected;
};

#include "fixture_cases.inc"

// Same algorithm as registrable_domain() in check_fixtures.py, over the
// fixture's public-suffix subset.
std::string SubsetRegistrableDomain(std::string_view host) {
  static const std::set<std::string, std::less<>> suffixes(kSuffixes.begin(),
                                                           kSuffixes.end());
  std::size_t previous = 0;
  for (std::size_t dot = host.find('.'); dot != std::string_view::npos;
       dot = host.find('.', dot + 1)) {
    if (suffixes.contains(host.substr(dot + 1))) {
      return std::string(host.substr(previous));
    }
    previous = dot + 1;
  }
  return std::string();
}

const std::vector<SiteGroupRule>& RuleSet(const std::string& name) {
  for (const RuleSetEntry& entry : kRuleSets) {
    if (entry.name == name) {
      return entry.rules;
    }
  }
  std::fprintf(stderr, "unknown rule set %s\n", name.c_str());
  std::abort();
}

std::optional<std::string> IdOf(const SiteGroupRule* rule) {
  return rule ? std::optional<std::string>(rule->id) : std::nullopt;
}

std::string Show(const std::optional<std::string>& value) {
  return value ? *value : "null";
}

std::string Show(const std::vector<SpacePlan>& plans) {
  std::string text;
  for (const SpacePlan& plan : plans) {
    text += plan.space_id.substr(0, 1) + "{";
    for (const PlannedGroup& group : plan.groups) {
      text += group.key + "[";
      for (std::size_t tab : group.tabs) {
        text += std::to_string(tab) + ",";
      }
      text += "] ";
    }
    text += "u[";
    for (std::size_t tab : plan.ungrouped) {
      text += std::to_string(tab) + ",";
    }
    text += "]} ";
  }
  return text;
}

bool SamePlans(const std::vector<SpacePlan>& actual,
               const std::vector<SpacePlan>& expected) {
  if (actual.size() != expected.size()) {
    return false;
  }
  for (const SpacePlan& want : expected) {
    bool found = false;
    for (const SpacePlan& got : actual) {
      found = found || got == want;
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

int passed = 0;
int total = 0;

void Report(bool ok, const std::string& id, const std::string& detail) {
  ++total;
  if (ok) {
    ++passed;
  } else {
    std::fprintf(stderr, "FAIL %s: %s\n", id.c_str(), detail.c_str());
  }
}

}  // namespace

int main() {
  Report(BaseRules() == kBaseSetFile && kBaseThreshold == kThresholdOff &&
             DefaultSettings().rules == kBaseSetFile,
         "base-set", "BaseRules() differs from base-set.json (D4)");
  for (const RuleSetEntry& entry : kRuleSets) {
    const std::vector<std::string> errors =
        ValidateSettings(SiteGroupSettings{kThresholdOff, entry.rules});
    Report(errors.empty(), "ruleSet " + entry.name,
           errors.empty() ? "" : errors.front());
  }
  for (const ConflictCase& c : kConflictCases) {
    const auto got = IdOf(FindConflict(c.domain, c.origin, RuleSet(c.rule_set)));
    Report(got == c.expected, c.id, "conflict " + Show(got));
  }
  for (const MatchCase& c : kMatchCases) {
    const auto got =
        c.host ? IdOf(MatchRule(*c.host, c.space_id, RuleSet(c.rule_set)))
               : std::nullopt;
    Report(got == c.expected, c.id,
           Show(c.host) + " -> " + Show(got) + ", expected " + Show(c.expected));
  }
  for (const ThresholdCase& c : kThresholdCases) {
    const std::vector<SpacePlan> got =
        PlanGroups(c.tabs, RuleSet(c.rule_set), c.threshold, c.existing,
                   &SubsetRegistrableDomain);
    Report(SamePlans(got, c.expected), c.id,
           "planned " + Show(got) + " expected " + Show(c.expected));
  }
  std::printf("C++ site-groups core smoke: %d/%d passed (%zu conflict, %zu "
              "match, %zu threshold)\n",
              passed, total, kConflictCases.size(), kMatchCases.size(),
              kThresholdCases.size());
  return passed == total ? 0 : 1;
}
