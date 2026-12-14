// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/navigation_setting_values.h"

#include <set>
#include <string>
#include <string_view>

#include "base/uuid.h"

namespace ahoi::sync {
namespace {

// Keys and values of routing format version 1 (navigation/link_routing.cc).
constexpr int kRoutingVersion = 1;
constexpr std::string_view kLastActiveTarget = "last_active";

bool IsLowercaseUuid(const std::string* text) {
  return text && base::Uuid::ParseLowercase(*text).is_valid();
}

bool IsMode(const std::string* mode) {
  return mode && (*mode == "normal_tab" || *mode == "quick_window");
}

bool IsVisibleAscii(char c) {
  return c >= 0x21 && c <= 0x7e;
}

// A superset of the hosts navigation::NormalizeRuleHost produces after GURL
// canonicalization: lowercase visible ASCII (IDNs are punycode, other bytes
// percent-escaped), never a URL delimiter or a port, one trailing dot
// stripped; an IPv6 literal stays bracketed. Empty labels such as a leading
// dot survive GURL and are therefore accepted.
bool IsCanonicalHostShape(std::string_view host) {
  if (host.empty() || host.size() > kMaxSyncedRoutingHostBytes) {
    return false;
  }
  if (host.front() == '[') {
    if (host.size() < 4 || host.back() != ']') {
      return false;
    }
    const std::string_view inner = host.substr(1, host.size() - 2);
    bool colon = false;
    for (const char c : inner) {
      colon |= c == ':';
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == ':' ||
            c == '.')) {
        return false;
      }
    }
    return colon;
  }
  if (host.back() == '.') {
    return false;
  }
  constexpr std::string_view kDelimiters = "/\\?#@:[]";
  for (const char c : host) {
    if (!IsVisibleAscii(c) || (c >= 'A' && c <= 'Z') ||
        kDelimiters.find(c) != std::string_view::npos) {
      return false;
    }
  }
  return true;
}

// navigation::NormalizeRulePathPrefix: "/" is stored as an absent prefix and
// a trailing "/" is removed; query and fragment never take part.
bool IsCanonicalPathShape(std::string_view path) {
  if (path.size() < 2 || path.size() > kMaxSyncedRoutingPathBytes ||
      path.front() != '/' || path.back() == '/') {
    return false;
  }
  for (const char c : path) {
    if (!IsVisibleAscii(c) || c == '?' || c == '#' || c == '\\') {
      return false;
    }
  }
  return true;
}

bool IsRoutingRule(const base::Value& value, std::set<std::string>* ids) {
  const base::DictValue* rule = value.GetIfDict();
  if (!rule) {
    return false;
  }
  const std::string* id = rule->FindString("id");
  const std::string* host = rule->FindString("host");
  const base::Value* path = rule->Find("path_prefix");
  const size_t expected_keys = path ? 7u : 6u;
  if (rule->size() != expected_keys || !IsLowercaseUuid(id) ||
      !rule->FindBool("enabled") || !rule->FindBool("include_subdomains") ||
      !host || !IsCanonicalHostShape(*host) ||
      !IsLowercaseUuid(rule->FindString("target_workspace_id")) ||
      !IsMode(rule->FindString("mode"))) {
    return false;
  }
  if (path && (!path->is_string() || !IsCanonicalPathShape(path->GetString()))) {
    return false;
  }
  // The native codec drops a duplicate; a synced value never carries one.
  return ids->insert(*id).second;
}

bool IsAcceleratorText(std::string_view text) {
  // shortcuts::Serialize: modifiers in the fixed order cmd, ctrl, alt, shift,
  // then the decimal key code 1-255 without a leading zero.
  constexpr std::string_view kModifiers[] = {"cmd+", "ctrl+", "alt+",
                                             "shift+"};
  for (const std::string_view modifier : kModifiers) {
    if (text.starts_with(modifier)) {
      text.remove_prefix(modifier.size());
    }
  }
  if (text.empty() || text.size() > 3 || text.front() == '0') {
    return false;
  }
  int key = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') {
      return false;
    }
    key = key * 10 + (c - '0');
  }
  return key >= 1 && key <= 0xff;
}

bool IsCommandId(std::string_view id) {
  if (id.empty() || id.size() > kMaxSyncedShortcutCommandIdBytes ||
      id.front() == '.' || id.back() == '.' ||
      id.find('.') == std::string_view::npos ||
      id.find("..") != std::string_view::npos) {
    return false;
  }
  for (const char c : id) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
          c == '.')) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool ValidateLinkRoutingSettingValue(const base::Value& value) {
  const base::DictValue* dict = value.GetIfDict();
  if (!dict || dict->size() != 4) {
    return false;
  }
  const base::Value* version = dict->Find("version");
  const base::ListValue* rules = dict->FindList("rules");
  const base::DictValue* default_route = dict->FindDict("default");
  if (!version || !version->is_int() || version->GetInt() != kRoutingVersion ||
      !dict->FindBool("enabled") || !rules ||
      rules->size() > kMaxSyncedRoutingRules || !default_route ||
      default_route->size() != 2 || !IsMode(default_route->FindString("mode"))) {
    return false;
  }
  const std::string* target = default_route->FindString("target");
  if (!target || (*target != kLastActiveTarget && !IsLowercaseUuid(target))) {
    return false;
  }
  std::set<std::string> ids;
  for (const base::Value& rule : *rules) {
    if (!IsRoutingRule(rule, &ids)) {
      return false;
    }
  }
  return true;
}

bool ValidateShortcutBindingsSettingValue(const base::Value& value) {
  const base::DictValue* dict = value.GetIfDict();
  if (!dict || dict->size() > kMaxSyncedShortcutCommands) {
    return false;
  }
  for (const auto& [id, accelerators] : *dict) {
    const base::ListValue* list = accelerators.GetIfList();
    // An empty list is a deliberate unbind and travels as such.
    if (!IsCommandId(id) || !list ||
        list->size() > kMaxSyncedAcceleratorsPerCommand) {
      return false;
    }
    std::set<std::string_view> seen;
    for (const base::Value& accelerator : *list) {
      const std::string* text = accelerator.GetIfString();
      if (!text || !IsAcceleratorText(*text) || !seen.insert(*text).second) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace ahoi::sync
