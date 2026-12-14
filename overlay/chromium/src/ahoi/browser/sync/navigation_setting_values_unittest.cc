// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/navigation_setting_values.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/sync/browser_setting_catalog.h"
#include "base/json/json_reader.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

constexpr char kRuleId[] = "0f6c2a8e-3b1d-4c5e-9a7f-1d2e3f405162";
constexpr char kWorkspaceId[] = "7a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";

base::Value Json(std::string_view text) {
  std::optional<base::Value> value =
      base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  EXPECT_TRUE(value.has_value()) << text;
  return value ? std::move(*value) : base::Value();
}

TEST(NavigationSettingValuesTest, CatalogKeepsNativePreferenceNames) {
  // sync may not include navigation/ (layer rule); the names are the native
  // preference names navigation::kLinkRoutingPref and
  // shortcuts::kShortcutBindingsPref.
  EXPECT_STREQ("ahoi.navigation.link_routing", kLinkRoutingSettingId);
  EXPECT_STREQ("ahoi.shortcuts.bindings", kShortcutBindingsSettingId);
  for (const char* id : {kLinkRoutingSettingId, kShortcutBindingsSettingId}) {
    const BrowserSettingDescriptor* descriptor = FindBrowserSetting(id);
    ASSERT_NE(nullptr, descriptor) << id;
    EXPECT_EQ(base::Value::Type::DICT, descriptor->value_kind);
    EXPECT_FALSE(descriptor->requires_syncable_flag);
    EXPECT_TRUE(ValidateBrowserSettingValue(id, base::Value()));
  }
}

// Byte shapes navigation::SerializeRoutingSettings writes (same key set,
// lowercase UUIDs, absent path prefix for "/").
TEST(NavigationSettingValuesTest, AcceptsNativeRoutingSerialization) {
  EXPECT_TRUE(ValidateLinkRoutingSettingValue(Json(
      R"({"version":1,"enabled":true,"rules":[],)"
      R"("default":{"target":"last_active","mode":"normal_tab"}})")));
  const base::Value value = Json(
      std::string(R"({"version":1,"enabled":false,"rules":[{"id":")") +
      kRuleId +
      R"(","enabled":true,"host":"example.org","include_subdomains":true,)"
      R"("path_prefix":"/docs","target_workspace_id":")" +
      kWorkspaceId +
      R"(","mode":"normal_tab"},{"id":"1b2c3d4e-5f60-4718-8293-a4b5c6d7e8f9",)"
      R"("enabled":false,"host":"[::1]","include_subdomains":false,)"
      R"("target_workspace_id":")" +
      kWorkspaceId + R"(","mode":"quick_window"}],"default":{"target":")" +
      kWorkspaceId + R"(","mode":"quick_window"}})");
  EXPECT_TRUE(ValidateLinkRoutingSettingValue(value));
  EXPECT_TRUE(ValidateBrowserSettingValue(kLinkRoutingSettingId, value));
}

TEST(NavigationSettingValuesTest, RejectsNonCanonicalRouting) {
  const std::string rule = std::string(R"({"id":")") + kRuleId +
                           R"(","enabled":true,"include_subdomains":false,)"
                           R"("target_workspace_id":")" +
                           kWorkspaceId + R"(","mode":"normal_tab",)";
  const auto settings = [](const std::string& rules) {
    return std::string(R"({"version":1,"enabled":true,"rules":[)") + rules +
           R"(],"default":{"target":"last_active","mode":"normal_tab"}})";
  };
  EXPECT_TRUE(ValidateLinkRoutingSettingValue(
      Json(settings(rule + R"("host":"example.org"})"))));
  for (const char* host : {"Example.org", "example.org.", "a b.org",
                           "user@example.org", "example.org:8080", "", "[zz]"}) {
    EXPECT_FALSE(ValidateLinkRoutingSettingValue(Json(
        settings(rule + R"("host":")" + host + R"("})"))))
        << host;
  }
  for (const char* path : {"/", "/a/", "a", "/a?b", "/a#b"}) {
    EXPECT_FALSE(ValidateLinkRoutingSettingValue(Json(settings(
        rule + R"("host":"example.org","path_prefix":")" + path + R"("})"))))
        << path;
  }
  // Duplicate rule ids, unknown keys and another format version stay out.
  const std::string valid = rule + R"("host":"example.org"})";
  EXPECT_FALSE(
      ValidateLinkRoutingSettingValue(Json(settings(valid + "," + valid))));
  EXPECT_FALSE(ValidateLinkRoutingSettingValue(
      Json(settings(rule + R"("host":"example.org","extra":1})"))));
  EXPECT_FALSE(ValidateLinkRoutingSettingValue(Json(
      R"({"version":2,"enabled":true,"rules":[],)"
      R"("default":{"target":"last_active","mode":"normal_tab"}})")));
  EXPECT_FALSE(ValidateLinkRoutingSettingValue(Json(
      R"({"version":1,"enabled":true,"rules":[],)"
      R"("default":{"target":"Workspace","mode":"normal_tab"}})")));
  EXPECT_FALSE(ValidateLinkRoutingSettingValue(base::Value("example.org")));
}

// shortcuts::Serialize output: Cmd+Shift+K and all four modifiers with F12.
TEST(NavigationSettingValuesTest, AcceptsNativeShortcutSerialization) {
  const base::Value value = Json(
      R"({"browser.command-bar":["cmd+shift+75","cmd+ctrl+alt+shift+123"],)"
      R"("workspace.3":[],"future.command":["ctrl+65"]})");
  EXPECT_TRUE(ValidateShortcutBindingsSettingValue(value));
  EXPECT_TRUE(ValidateBrowserSettingValue(kShortcutBindingsSettingId, value));
}

TEST(NavigationSettingValuesTest, RejectsMalformedShortcuts) {
  for (const char* text :
       {R"({"browser.command-bar":["shift+cmd+75"]})",
        R"({"browser.command-bar":["cmd+cmd+75"]})",
        R"({"browser.command-bar":["cmd+0"]})",
        R"({"browser.command-bar":["cmd+256"]})",
        R"({"browser.command-bar":["cmd+075"]})",
        R"({"browser.command-bar":["cmd+K"]})",
        R"({"browser.command-bar":["cmd+75","cmd+75"]})",
        R"({"browser.command-bar":"cmd+75"})",
        R"({"Browser.Command":["cmd+75"]})",
        R"({"nodot":["cmd+75"]})"}) {
    EXPECT_FALSE(ValidateShortcutBindingsSettingValue(Json(text))) << text;
  }
}

}  // namespace
}  // namespace ahoi::sync
