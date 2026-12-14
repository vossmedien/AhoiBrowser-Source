// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the shared SITEGROUPS fixture (fixtures/site-groups/*.json, mirrored
// byte-identically to testdata/) against the Chromium planner. The iOS planner
// runs the same file; tools/site_groups/check_fixtures.py is the reference.

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "ahoi/browser/ui/site_groups/site_group_planner.h"
#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "base/base_paths.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/path_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::site_groups {
namespace {

base::DictValue ReadFixture(const char* name) {
  base::FilePath root;
  EXPECT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  const base::FilePath path =
      root.AppendASCII("ahoi/browser/ui/site_groups/testdata").AppendASCII(name);
  std::string bytes;
  EXPECT_TRUE(base::ReadFileToString(path, &bytes)) << path;
  std::optional<base::DictValue> document =
      base::JSONReader::ReadDict(bytes, base::JSON_PARSE_RFC);
  EXPECT_TRUE(document) << path;
  return document ? std::move(*document) : base::DictValue();
}

std::optional<std::string> OptionalString(const base::DictValue& value,
                                          const char* key) {
  const std::string* text = value.FindString(key);
  return text ? std::optional<std::string>(*text) : std::nullopt;
}

class SiteGroupFixtureTest : public testing::Test {
 protected:
  void SetUp() override {
    base_ = ReadFixture("base-set.json");
    cases_ = ReadFixture("matching-cases.json");
    for (const auto [letter, id] : *cases_.FindDict("spaces")) {
      spaces_[letter] = id.GetString();
    }
    const auto base = SettingsFromValue(base_);
    ASSERT_TRUE(base.has_value()) << base.error();
    for (const auto [name, spec] : *cases_.FindDict("ruleSets")) {
      ASSERT_EQ("base-set.json", *spec.GetDict().FindString("extends"));
      std::set<std::string> disabled;
      if (const base::ListValue* list = spec.GetDict().FindList("disable")) {
        for (const base::Value& id : *list) {
          disabled.insert(id.GetString());
        }
      }
      SiteGroupSettings settings = *base;
      for (SiteGroupRule& rule : settings.rules) {
        rule.enabled = rule.enabled && !disabled.contains(rule.id);
      }
      if (const base::ListValue* list = spec.GetDict().FindList("add")) {
        for (const base::Value& item : *list) {
          auto rule = RuleFromValue(item.GetDict());
          ASSERT_TRUE(rule.has_value()) << rule.error();
          settings.rules.push_back(*rule);
        }
      }
      EXPECT_EQ(std::vector<std::string>(), ValidateSettings(settings)) << name;
      rule_sets_[name] = settings.rules;
    }
  }

  const base::ListValue& Cases(const char* key) {
    return *cases_.FindList(key);
  }

  base::DictValue base_;
  base::DictValue cases_;
  std::map<std::string, std::string> spaces_;
  std::map<std::string, std::vector<SiteGroupRule>> rule_sets_;
};

TEST_F(SiteGroupFixtureTest, BaseSetMatchesDecisionD4) {
  const auto parsed = SettingsFromValue(base_);
  ASSERT_TRUE(parsed.has_value()) << parsed.error();
  EXPECT_EQ(DefaultSettings(), *parsed);
  EXPECT_EQ(base_, SettingsToValue(*parsed));
}

TEST_F(SiteGroupFixtureTest, NormalizationCases) {
  for (const base::Value& item : Cases("normalizationCases")) {
    const base::DictValue& c = item.GetDict();
    const auto got = NormalizeRuleDomain(*c.FindString("input"));
    SCOPED_TRACE(*c.FindString("id"));
    if (const std::string* expected = c.FindString("expected")) {
      ASSERT_TRUE(got.has_value()) << DomainInputErrorCode(got.error());
      EXPECT_EQ(*expected, *got);
    } else {
      ASSERT_FALSE(got.has_value()) << *got;
      EXPECT_EQ(*c.FindString("error"), DomainInputErrorCode(got.error()));
    }
  }
}

TEST_F(SiteGroupFixtureTest, ConflictCases) {
  for (const base::Value& item : Cases("conflictCases")) {
    const base::DictValue& c = item.GetDict();
    const RuleOrigin origin = *c.FindString("origin") == "base"
                                  ? RuleOrigin::kBase
                                  : RuleOrigin::kUser;
    const SiteGroupRule* rule = FindConflict(
        *c.FindString("domain"), origin, rule_sets_[*c.FindString("ruleSet")]);
    EXPECT_EQ(OptionalString(c, "expectedConflict"),
              rule ? std::optional<std::string>(rule->id) : std::nullopt)
        << *c.FindString("id");
  }
}

TEST_F(SiteGroupFixtureTest, MatchCases) {
  for (const base::Value& item : Cases("matchCases")) {
    const base::DictValue& c = item.GetDict();
    const std::optional<std::string> host =
        HostForUrl(GURL(*c.FindString("url")));
    const SiteGroupRule* rule =
        host ? MatchRule(*host, spaces_[*c.FindString("space")],
                         rule_sets_[*c.FindString("ruleSet")])
             : nullptr;
    EXPECT_EQ(OptionalString(c, "expectedRule"),
              rule ? std::optional<std::string>(rule->id) : std::nullopt)
        << *c.FindString("id") << " " << *c.FindString("url");
  }
}

// Uses the full Public Suffix List compiled into //net, not the fixture
// subset; every fixture host has the same eTLD+1 under both.
TEST_F(SiteGroupFixtureTest, ThresholdCases) {
  for (const base::Value& item : Cases("thresholdCases")) {
    const base::DictValue& c = item.GetDict();
    SCOPED_TRACE(*c.FindString("id"));
    std::vector<SiteGroupTab> tabs;
    for (const base::Value& tab : *c.FindList("tabs")) {
      tabs.push_back(SiteGroupTab{
          .url = GURL(*tab.GetDict().FindString("url")),
          .space_id = spaces_[*tab.GetDict().FindString("space")]});
    }
    std::vector<AutoGroupId> existing;
    if (const base::DictValue* groups = c.FindDict("existingAutoGroups")) {
      for (const auto [letter, domains] : *groups) {
        for (const base::Value& domain : domains.GetList()) {
          existing.push_back({spaces_[letter], "", domain.GetString()});
        }
      }
    }
    std::vector<SpacePlan> expected;
    for (const auto [letter, plan] : *c.FindDict("expected")) {
      SpacePlan& space = expected.emplace_back();
      space.space_id = spaces_[letter];
      for (const base::Value& group : *plan.GetDict().FindList("groups")) {
        PlannedGroup& planned = space.groups.emplace_back();
        planned.key = *group.GetDict().FindString("key");
        for (const base::Value& index : *group.GetDict().FindList("tabs")) {
          planned.tabs.push_back(static_cast<size_t>(index.GetInt()));
        }
      }
      for (const base::Value& index : *plan.GetDict().FindList("ungrouped")) {
        space.ungrouped.push_back(static_cast<size_t>(index.GetInt()));
      }
    }
    std::vector<SpacePlan> got =
        Plan(tabs, rule_sets_[*c.FindString("ruleSet")],
             *c.FindInt("threshold"), existing);
    auto by_space = [](const SpacePlan& a, const SpacePlan& b) {
      return a.space_id < b.space_id;
    };
    std::sort(got.begin(), got.end(), by_space);
    std::sort(expected.begin(), expected.end(), by_space);
    EXPECT_EQ(expected, got);
  }
}

TEST(SiteGroupPlannerTest, ExcludedAndExemptTabs) {
  const std::string space = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
  std::vector<SiteGroupTab> tabs = {
      {.url = GURL("https://www.youtube.com/1"), .space_id = space},
      {.url = GURL("https://www.youtube.com/2"),
       .space_id = space,
       .eligible = false},
      {.url = GURL("https://www.youtube.com/3"),
       .space_id = space,
       .exempt = true},
      {.url = GURL("https://m.youtube.com/4"),
       .space_id = space,
       .partition = "site-session"},
  };
  const std::vector<SpacePlan> got = Plan(tabs, BaseRules(), 0, {});
  ASSERT_EQ(1u, got.size());
  EXPECT_EQ((std::vector<PlannedGroup>{{"base-youtube", "", {0}},
                                       {"base-youtube", "site-session", {3}}}),
            got[0].groups);
  EXPECT_EQ(std::vector<size_t>{2}, got[0].ungrouped);
}

TEST(SiteGroupRulesTest, RejectsInvalidSettings) {
  base::DictValue valid = SettingsToValue(DefaultSettings());
  const std::vector<std::pair<const char*, base::DictValue>> invalid = [&] {
    std::vector<std::pair<const char*, base::DictValue>> list;
    auto mutate = [&](const char* name, auto change) {
      base::DictValue copy = valid.Clone();
      change(copy.FindList("rules")->front().GetDict(), copy);
      list.emplace_back(name, std::move(copy));
    };
    mutate("threshold one", [](auto&, auto& d) { d.Set("threshold", 1); });
    mutate("threshold eleven", [](auto&, auto& d) { d.Set("threshold", 11); });
    mutate("unknown color", [](auto& r, auto&) { r.Set("color", "black"); });
    mutate("uppercase domain", [](auto& r, auto&) {
      r.Set("domains", base::ListValue().Append("YouTube.com"));
    });
    mutate("extra field", [](auto& r, auto&) { r.Set("icon", "x"); });
    mutate("bad space", [](auto& r, auto&) {
      r.Set("spaces", base::ListValue().Append("A"));
    });
    mutate("missing origin", [](auto& r, auto&) { r.Remove("origin"); });
    mutate("base origin on user id",
           [](auto& r, auto&) { r.Set("id", "user-youtube"); });
    mutate("same-origin duplicate", [](auto& r, auto&) {
      r.Set("domains", base::ListValue().Append("reddit.com"));
    });
    return list;
  }();
  for (const auto& [name, value] : invalid) {
    EXPECT_FALSE(SettingsFromValue(value).has_value()) << name;
  }
}

TEST(SiteGroupRulesTest, RestoreBaseSetKeepsUserRules) {
  SiteGroupSettings settings = DefaultSettings();
  settings.rules[0].enabled = false;
  settings.rules[1].name = "Forum";
  settings.rules.erase(settings.rules.begin() + 2);
  SiteGroupRule user;
  user.id = "user-music";
  user.name = "Music";
  user.domains = {"music.youtube.com"};
  user.color = "pink";
  settings.rules.insert(settings.rules.begin(), user);
  settings.threshold = 3;
  const SiteGroupSettings restored = RestoreBaseSet(settings);
  std::vector<SiteGroupRule> expected = BaseRules();
  expected.push_back(user);
  EXPECT_EQ(expected, restored.rules);
  EXPECT_EQ(3, restored.threshold);
}

}  // namespace
}  // namespace ahoi::site_groups
