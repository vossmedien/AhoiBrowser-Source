// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_EDIT_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_EDIT_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_core.h"

namespace ahoi::site_groups {

// Every way to change the rules, shared by the sidebar's menus and the
// settings page. Each function changes `settings` completely or not at all and
// answers with an error name, which is empty on success: "unknownRule",
// "nameEmpty", "nameTooLong", "domainEmpty", "domainPath", "domainInvalid",
// "domainTaken", "tooManyRules", "invalidRequest".

// What the user typed. An absent field keeps its value.
struct RuleChange {
  RuleChange();
  RuleChange(const RuleChange&);
  RuleChange& operator=(const RuleChange&);
  ~RuleChange();

  std::optional<std::string> name;
  // Addresses or domains as typed, one per entry (SG-S3).
  std::optional<std::vector<std::string>> domains;
  std::optional<std::string> color;
  std::optional<std::vector<std::string>> spaces;
  std::optional<bool> enabled;
};

// A new rule at the end. Without a name it is named after its first domain and
// without a color it gets ColorForKey(). `id` receives the new rule's id.
std::string AddRule(SiteGroupSettings& settings,
                    const RuleChange& change,
                    std::string* id = nullptr);
std::string UpdateRule(SiteGroupSettings& settings,
                       std::string_view id,
                       const RuleChange& change);
// Adds `domain` to a rule and takes it from the rule of the same origin that
// had it before (SG-M3). A rule that loses its last domain goes away.
std::string MoveDomainToRule(SiteGroupSettings& settings,
                             std::string_view id,
                             std::string_view domain);
// A base rule is switched off, a rule of the user is deleted.
std::string RemoveRule(SiteGroupSettings& settings, std::string_view id);
std::string MoveRule(SiteGroupSettings& settings,
                     std::string_view id,
                     int delta);

// The palette color of a group nobody chose a color for; always the same one
// for the same key.
std::string ColorForKey(std::string_view key);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_EDIT_H_
