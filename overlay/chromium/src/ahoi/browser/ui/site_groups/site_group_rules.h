// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_RULES_H_
#define AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_RULES_H_

#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "base/types/expected.h"
#include "base/values.h"

class GURL;

namespace ahoi::site_groups {

// Chromium side of the rule model: JSON (schemas/site-groups.schema.json) to
// and from base::Value, settings input normalization and URL hosts. Host
// canonicalization (lowercase, IDN to Punycode via UTS 46) comes from GURL.

// Rejection reasons of NormalizeRuleDomain; codes equal the fixture's
// normalizationCases "error" values.
enum class DomainInputError {
  kEmpty,
  kScheme,
  kPath,
  kInvalid,
  kIpLiteral,
  kSingleLabel,
};
std::string_view DomainInputErrorCode(DomainInputError error);

// Settings input (SG-S3, A7) to a canonical rule domain: trimmed, reduced to
// its host for an http(s) URL, rejected with a path or another scheme,
// lowercase Punycode without port or one trailing dot, and one leading "www."
// label dropped so a pasted address means the whole site.
base::expected<std::string, DomainInputError> NormalizeRuleDomain(
    std::string_view input);

// Groupable canonical host of a main-frame URL (SG-M4, SG-M5): http(s) only,
// port and one trailing dot ignored. nullopt for every other URL.
std::optional<std::string> HostForUrl(const GURL& url);

// Strict parse of a settings document: unknown keys, schema violations and
// SG-M3 conflicts reject the whole document with a diagnostic.
base::expected<SiteGroupSettings, std::string> SettingsFromValue(
    const base::DictValue& value);
base::DictValue SettingsToValue(const SiteGroupSettings& settings);

base::expected<SiteGroupRule, std::string> RuleFromValue(
    const base::DictValue& value);
base::DictValue RuleToValue(const SiteGroupRule& rule);

}  // namespace ahoi::site_groups

#endif  // AHOI_BROWSER_UI_SITE_GROUPS_SITE_GROUP_RULES_H_
