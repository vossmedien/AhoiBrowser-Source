// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_edit.h"

#include <algorithm>
#include <string>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::site_groups {
namespace {

const SiteGroupRule* Rule(const SiteGroupSettings& settings,
                          std::string_view id) {
  const auto rule = std::ranges::find(settings.rules, id, &SiteGroupRule::id);
  return rule == settings.rules.end() ? nullptr : &*rule;
}

RuleChange Domains(std::vector<std::string> domains) {
  RuleChange change;
  change.domains = std::move(domains);
  return change;
}

TEST(SiteGroupEditTest, NamesANewRuleAfterItsSite) {
  SiteGroupSettings settings = DefaultSettings();
  std::string id;
  EXPECT_EQ("", AddRule(settings, Domains({"https://www.GitHub.com"}), &id));
  const SiteGroupRule* const rule = Rule(settings, id);
  ASSERT_TRUE(rule);
  EXPECT_EQ("github.com", rule->name);
  EXPECT_EQ(std::vector<std::string>{"github.com"}, rule->domains);
  EXPECT_EQ(ColorForKey("github.com"), rule->color);
  EXPECT_TRUE(ValidateSettings(settings).empty());
}

TEST(SiteGroupEditTest, RejectsWrongInputWithoutChangingAnything) {
  SiteGroupSettings settings = DefaultSettings();
  ASSERT_EQ("", AddRule(settings, Domains({"github.com"})));
  const SiteGroupSettings before = settings;
  EXPECT_EQ("domainEmpty", AddRule(settings, Domains({" "})));
  EXPECT_EQ("domainPath", AddRule(settings, Domains({"example.org/path"})));
  EXPECT_EQ("domainInvalid", AddRule(settings, Domains({"localhost"})));
  EXPECT_EQ("domainTaken", AddRule(settings, Domains({"github.com"})));
  RuleChange unnamed;
  unnamed.name = " ";
  EXPECT_EQ("nameEmpty", UpdateRule(settings, "base-x", unnamed));
  EXPECT_EQ("unknownRule", UpdateRule(settings, "missing", unnamed));
  EXPECT_EQ(before, settings);
}

TEST(SiteGroupEditTest, MovesASiteBetweenOwnRules) {
  SiteGroupSettings settings = DefaultSettings();
  std::string first;
  std::string second;
  ASSERT_EQ("", AddRule(settings, Domains({"a.example"}), &first));
  ASSERT_EQ("", AddRule(settings, Domains({"b.example"}), &second));
  EXPECT_EQ("", MoveDomainToRule(settings, second, "a.example"));
  EXPECT_FALSE(Rule(settings, first));
  EXPECT_EQ((std::vector<std::string>{"b.example", "a.example"}),
            Rule(settings, second)->domains);
  EXPECT_EQ(RuleKind::kCollection, Rule(settings, second)->kind);
}

TEST(SiteGroupEditTest, KeepsABaseRuleWhenItIsRemoved) {
  SiteGroupSettings settings = DefaultSettings();
  EXPECT_EQ("", RemoveRule(settings, "base-reddit"));
  ASSERT_TRUE(Rule(settings, "base-reddit"));
  EXPECT_FALSE(Rule(settings, "base-reddit")->enabled);

  std::string id;
  ASSERT_EQ("", AddRule(settings, Domains({"a.example"}), &id));
  EXPECT_EQ("", RemoveRule(settings, id));
  EXPECT_FALSE(Rule(settings, id));
}

TEST(SiteGroupEditTest, ReordersWithinTheList) {
  SiteGroupSettings settings = DefaultSettings();
  EXPECT_EQ("invalidRequest", MoveRule(settings, "base-youtube", -1));
  EXPECT_EQ("", MoveRule(settings, "base-youtube", 1));
  EXPECT_EQ("base-reddit", settings.rules[0].id);
  EXPECT_EQ("base-youtube", settings.rules[1].id);
}

}  // namespace
}  // namespace ahoi::site_groups
