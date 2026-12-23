// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/settings/site_groups_settings_model.h"

#include <utility>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "base/uuid.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::settings {
namespace {

base::DictValue Payload(const char* key, base::Value value) {
  base::DictValue payload;
  payload.Set(key, std::move(value));
  return payload;
}

TEST(SiteGroupsSettingsModelTest, ShowsTheBuiltInGroups) {
  const std::vector<LinkRoutingWorkspace> workspaces{
      {.id = base::Uuid::GenerateRandomV4(), .name = "Arbeit"}};
  const base::DictValue state = BuildSiteGroupsState(
      site_groups::DefaultSettings(), workspaces, true, true);
  const base::ListValue& rules = *state.FindList("rules");
  ASSERT_EQ(5u, rules.size());
  EXPECT_EQ("YouTube", *rules[0].GetDict().FindString("name"));
  EXPECT_EQ("x.com, twitter.com", *rules[3].GetDict().FindString("domains"));
  EXPECT_EQ(true, rules[0].GetDict().FindBool("base"));
  EXPECT_EQ(9u, state.FindList("colors")->size());
  EXPECT_EQ(1u, state.FindList("workspaces")->size());
}

TEST(SiteGroupsSettingsModelTest, AddsACollectionFromOneLine) {
  site_groups::SiteGroupSettings settings = site_groups::DefaultSettings();
  base::DictValue payload;
  payload.Set("name", "Arbeit");
  payload.Set("domains", "github.com, https://linear.app");
  EXPECT_EQ("", ApplySiteGroupsAction(settings, "addRule", payload));
  const site_groups::SiteGroupRule& rule = settings.rules.back();
  EXPECT_EQ("Arbeit", rule.name);
  EXPECT_EQ((std::vector<std::string>{"github.com", "linear.app"}),
            rule.domains);
  EXPECT_EQ(site_groups::RuleKind::kCollection, rule.kind);
}

TEST(SiteGroupsSettingsModelTest, RejectsWrongRequests) {
  site_groups::SiteGroupSettings settings = site_groups::DefaultSettings();
  const site_groups::SiteGroupSettings before = settings;
  EXPECT_EQ("invalidRequest",
            ApplySiteGroupsAction(settings, "setThreshold",
                                  Payload("threshold", base::Value(1))));
  EXPECT_EQ("invalidRequest", ApplySiteGroupsAction(settings, "unknown", {}));
  EXPECT_EQ("invalidRequest",
            ApplySiteGroupsAction(settings, "addRule",
                                  Payload("domains", base::Value(3))));
  base::DictValue color = Payload("color", base::Value("ultraviolet"));
  color.Set("id", "base-x");
  EXPECT_EQ("invalidRequest",
            ApplySiteGroupsAction(settings, "updateRule", color));
  EXPECT_EQ(before, settings);
  for (const char* const error :
       {"domainEmpty", "domainPath", "domainInvalid", "domainTaken",
        "nameEmpty", "nameTooLong", "tooManyRules", "unknownRule", "managed",
        "invalidRequest"}) {
    EXPECT_FALSE(SiteGroupsErrorLabel(error).empty());
  }
}

TEST(SiteGroupsSettingsModelTest, RestoresTheBuiltInGroups) {
  site_groups::SiteGroupSettings settings = site_groups::DefaultSettings();
  ASSERT_EQ(
      "", ApplySiteGroupsAction(settings, "addRule",
                                Payload("domains", base::Value("a.example"))));
  ASSERT_EQ("", ApplySiteGroupsAction(settings, "removeRule",
                                      Payload("id", base::Value("base-x"))));
  EXPECT_EQ("", ApplySiteGroupsAction(settings, "restoreBase", {}));
  EXPECT_EQ(6u, settings.rules.size());
  EXPECT_TRUE(settings.rules[3].enabled);
}

}  // namespace
}  // namespace ahoi::settings
