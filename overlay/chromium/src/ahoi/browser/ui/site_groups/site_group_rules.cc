// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/site_groups/site_group_rules.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/types/expected_macros.h"
#include "url/gurl.h"

namespace ahoi::site_groups {

namespace {

constexpr char kVersionKey[] = "version";
constexpr char kThresholdKey[] = "threshold";
constexpr char kRulesKey[] = "rules";
constexpr char kIdKey[] = "id";
constexpr char kKindKey[] = "kind";
constexpr char kNameKey[] = "name";
constexpr char kDomainsKey[] = "domains";
constexpr char kColorKey[] = "color";
constexpr char kSpacesKey[] = "spaces";
constexpr char kEnabledKey[] = "enabled";
constexpr char kOriginKey[] = "origin";

constexpr std::array<std::string_view, 3> kSettingsKeys = {
    kVersionKey, kThresholdKey, kRulesKey};
constexpr std::array<std::string_view, 8> kRuleKeys = {
    kIdKey,     kKindKey,  kNameKey,    kDomainsKey,
    kColorKey,  kSpacesKey, kEnabledKey, kOriginKey};

template <std::size_t N>
std::optional<std::string> FindUnknownKey(
    const base::DictValue& value,
    const std::array<std::string_view, N>& known) {
  for (const auto [key, unused] : value) {
    if (std::find(known.begin(), known.end(), key) == known.end()) {
      return key;
    }
  }
  return std::nullopt;
}

std::string_view StripOneTrailingDot(std::string_view host) {
  if (!host.empty() && host.back() == '.') {
    host.remove_suffix(1);
  }
  return host;
}

// Canonical host without one trailing dot; nullopt for an empty host or an
// empty label (reference: "..").
std::optional<std::string> CanonicalHost(std::string_view gurl_host) {
  const std::string_view host = StripOneTrailingDot(gurl_host);
  if (host.empty() || host.find("..") != std::string_view::npos) {
    return std::nullopt;
  }
  return std::string(host);
}

bool IsIpLiteral(std::string_view host) {
  const GURL probe(base::StrCat({"http://", host, "/"}));
  return probe.is_valid() && probe.HostIsIPAddress();
}

base::expected<std::vector<std::string>, std::string> StringList(
    const base::DictValue& value,
    std::string_view key,
    bool required) {
  std::vector<std::string> items;
  const base::ListValue* list = value.FindList(key);
  if (!list) {
    if (required || value.contains(key)) {
      return base::unexpected(base::StrCat({std::string(key), " missing"}));
    }
    return items;
  }
  for (const base::Value& item : *list) {
    if (!item.is_string()) {
      return base::unexpected(base::StrCat({std::string(key), " not strings"}));
    }
    items.push_back(item.GetString());
  }
  return items;
}

base::ListValue ToList(const std::vector<std::string>& items) {
  base::ListValue list;
  for (const std::string& item : items) {
    list.Append(item);
  }
  return list;
}

}  // namespace

std::string_view DomainInputErrorCode(DomainInputError error) {
  switch (error) {
    case DomainInputError::kEmpty:
      return "empty";
    case DomainInputError::kScheme:
      return "scheme";
    case DomainInputError::kPath:
      return "path";
    case DomainInputError::kInvalid:
      return "invalid";
    case DomainInputError::kIpLiteral:
      return "ip_literal";
    case DomainInputError::kSingleLabel:
      return "single_label";
  }
}

base::expected<std::string, DomainInputError> NormalizeRuleDomain(
    std::string_view input) {
  const std::string_view text =
      base::TrimWhitespaceASCII(input, base::TRIM_ALL);
  if (text.empty()) {
    return base::unexpected(DomainInputError::kEmpty);
  }
  std::optional<std::string> host;
  if (const std::size_t separator = text.find("://");
      separator != std::string_view::npos) {
    const std::string scheme = base::ToLowerASCII(text.substr(0, separator));
    if (scheme != "http" && scheme != "https") {
      return base::unexpected(DomainInputError::kScheme);
    }
    host = HostForUrl(GURL(text));
  } else {
    if (text.find('/') != std::string_view::npos) {
      return base::unexpected(DomainInputError::kPath);
    }
    // Characters GURL would read as port, userinfo, query or fragment.
    if (text.find_first_of(":?#@\\% ") != std::string_view::npos) {
      return base::unexpected(DomainInputError::kInvalid);
    }
    const GURL probe(base::StrCat({"http://", text, "/"}));
    if (probe.is_valid()) {
      host = CanonicalHost(probe.host());
    }
  }
  if (!host) {
    return base::unexpected(DomainInputError::kInvalid);
  }
  if (IsIpLiteral(*host)) {
    return base::unexpected(DomainInputError::kIpLiteral);
  }
  std::vector<std::string_view> labels = base::SplitStringPiece(
      *host, ".", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  for (std::string_view label : labels) {
    if (!IsDnsLabel(label)) {
      return base::unexpected(DomainInputError::kInvalid);
    }
  }
  if (labels.size() < 2) {
    return base::unexpected(DomainInputError::kSingleLabel);
  }
  if (labels.size() > 2 && labels.front() == "www") {
    labels.erase(labels.begin());
  }
  std::string domain = base::JoinString(labels, ".");
  // Stricter than the reference: also the schema's TLD pattern, so input that
  // cannot be stored is rejected before saving (SG-S3).
  if (!IsCanonicalDomain(domain)) {
    return base::unexpected(DomainInputError::kInvalid);
  }
  return domain;
}

std::optional<std::string> HostForUrl(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return CanonicalHost(url.host());
}

base::expected<SiteGroupRule, std::string> RuleFromValue(
    const base::DictValue& value) {
  if (const auto unknown = FindUnknownKey(value, kRuleKeys)) {
    return base::unexpected("unexpected rule property " + *unknown);
  }
  const std::string* id = value.FindString(kIdKey);
  const std::string* kind = value.FindString(kKindKey);
  const std::string* name = value.FindString(kNameKey);
  const std::string* color = value.FindString(kColorKey);
  const std::optional<bool> enabled = value.FindBool(kEnabledKey);
  const std::string* origin = value.FindString(kOriginKey);
  if (!id || !kind || !name || !color || !enabled || !origin) {
    return base::unexpected("rule misses a required property");
  }
  SiteGroupRule rule;
  rule.id = *id;
  if (*kind == "site") {
    rule.kind = RuleKind::kSite;
  } else if (*kind == "collection") {
    rule.kind = RuleKind::kCollection;
  } else {
    return base::unexpected(*id + ": unknown kind");
  }
  if (*origin == "base") {
    rule.origin = RuleOrigin::kBase;
  } else if (*origin == "user") {
    rule.origin = RuleOrigin::kUser;
  } else {
    return base::unexpected(*id + ": unknown origin");
  }
  rule.name = *name;
  rule.color = *color;
  rule.enabled = *enabled;
  ASSIGN_OR_RETURN(rule.domains, StringList(value, kDomainsKey, true));
  ASSIGN_OR_RETURN(rule.spaces, StringList(value, kSpacesKey, false));
  return rule;
}

base::DictValue RuleToValue(const SiteGroupRule& rule) {
  base::DictValue value;
  value.Set(kIdKey, rule.id);
  value.Set(kKindKey, rule.kind == RuleKind::kSite ? "site" : "collection");
  value.Set(kNameKey, rule.name);
  value.Set(kDomainsKey, ToList(rule.domains));
  value.Set(kColorKey, rule.color);
  if (!rule.spaces.empty()) {
    value.Set(kSpacesKey, ToList(rule.spaces));
  }
  value.Set(kEnabledKey, rule.enabled);
  value.Set(kOriginKey, rule.origin == RuleOrigin::kBase ? "base" : "user");
  return value;
}

base::expected<SiteGroupSettings, std::string> SettingsFromValue(
    const base::DictValue& value) {
  if (const auto unknown = FindUnknownKey(value, kSettingsKeys)) {
    return base::unexpected("unexpected settings property " + *unknown);
  }
  const std::optional<int> version = value.FindInt(kVersionKey);
  const std::optional<int> threshold = value.FindInt(kThresholdKey);
  const base::ListValue* rules = value.FindList(kRulesKey);
  if (version != kSettingsVersion || !threshold || !rules) {
    return base::unexpected("settings need version 1, threshold and rules");
  }
  SiteGroupSettings settings;
  settings.threshold = *threshold;
  for (const base::Value& item : *rules) {
    if (!item.is_dict()) {
      return base::unexpected("rule is not an object");
    }
    ASSIGN_OR_RETURN(SiteGroupRule rule, RuleFromValue(item.GetDict()));
    settings.rules.push_back(std::move(rule));
  }
  const std::vector<std::string> errors = ValidateSettings(settings);
  if (!errors.empty()) {
    return base::unexpected(errors.front());
  }
  return settings;
}

base::DictValue SettingsToValue(const SiteGroupSettings& settings) {
  base::ListValue rules;
  for (const SiteGroupRule& rule : settings.rules) {
    rules.Append(RuleToValue(rule));
  }
  base::DictValue value;
  value.Set(kVersionKey, kSettingsVersion);
  value.Set(kThresholdKey, settings.threshold);
  value.Set(kRulesKey, std::move(rules));
  return value;
}

}  // namespace ahoi::site_groups
