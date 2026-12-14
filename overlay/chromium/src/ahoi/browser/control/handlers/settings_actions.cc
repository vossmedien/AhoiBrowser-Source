// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/settings_actions.h"

#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

namespace ahoi::control::settings_actions {
namespace {

constexpr char kNotAllowed[] = "not_allowed";

enum class SettingKind {
  kBoolean,
  kSidebarDensity,
  kAutoHideDelayMs,
  kPrivacyMode,
};

// A policy-controlled preference must not be written by a client. The settings
// UI hides the same controls, so the control surface fails closed instead of
// writing a value that the policy would override on the next read.
enum class SettingGate {
  kNone,
  kBookmarkShelf,
  kFavorites,
};

struct SettingEntry {
  std::string_view key;
  SettingKind kind;
  SettingGate gate;
};

// The complete allowlist. Adding a key here is a product decision: it widens the
// surface for every token that holds `read` or `admin`.
constexpr SettingEntry kAllowlist[] = {
    {kSettingGlassEnabled, SettingKind::kBoolean, SettingGate::kNone},
    {kSettingSidebarPageTintEnabled, SettingKind::kBoolean, SettingGate::kNone},
    {kSettingSidebarBookmarkShelfVisible, SettingKind::kBoolean,
     SettingGate::kBookmarkShelf},
    {kSettingSidebarFavoritesVisible, SettingKind::kBoolean,
     SettingGate::kFavorites},
    {kSettingSidebarDensity, SettingKind::kSidebarDensity, SettingGate::kNone},
    {kSettingFloatingNavigationAutoHideEnabled, SettingKind::kBoolean,
     SettingGate::kNone},
    {kSettingFloatingNavigationRevealNotchEnabled, SettingKind::kBoolean,
     SettingGate::kNone},
    {kSettingFloatingNavigationAutoHideDelayMs, SettingKind::kAutoHideDelayMs,
     SettingGate::kNone},
    {kSettingPrivacyMode, SettingKind::kPrivacyMode, SettingGate::kNone},
};

const SettingEntry* FindEntry(std::string_view key) {
  for (const SettingEntry& entry : kAllowlist) {
    if (entry.key == key) {
      return &entry;
    }
  }
  return nullptr;
}

bool GateAllows(const SettingEntry& entry, const PrefService& prefs) {
  switch (entry.gate) {
    case SettingGate::kNone:
      return true;
    case SettingGate::kBookmarkShelf:
      return appearance::CanToggleSidebarBookmarkShelf(prefs);
    case SettingGate::kFavorites:
      return appearance::CanToggleSidebarFavorites(prefs);
  }
  return false;
}

// The schema vocabulary for the sidebar density values. The stored pref keeps
// the product's integer encoding; only the control surface speaks names.
std::string_view SidebarDensityName(appearance::SidebarDensity density) {
  switch (density) {
    case appearance::SidebarDensity::kCompact:
      return "compact";
    case appearance::SidebarDensity::kStandard:
      return "standard";
    case appearance::SidebarDensity::kComfortable:
      return "comfortable";
  }
  return "standard";
}

std::optional<appearance::SidebarDensity> ParseSidebarDensity(
    std::string_view value) {
  if (value == "compact") {
    return appearance::SidebarDensity::kCompact;
  }
  if (value == "standard") {
    return appearance::SidebarDensity::kStandard;
  }
  if (value == "comfortable") {
    return appearance::SidebarDensity::kComfortable;
  }
  return std::nullopt;
}

// Reads one allowlisted preference in its schema representation.
base::Value ReadValue(const SettingEntry& entry, const PrefService& prefs) {
  switch (entry.kind) {
    case SettingKind::kBoolean:
      return base::Value(prefs.GetBoolean(entry.key));
    case SettingKind::kSidebarDensity:
      return base::Value(std::string(
          SidebarDensityName(appearance::GetSidebarDensity(prefs))));
    case SettingKind::kAutoHideDelayMs:
      return base::Value(prefs.GetInteger(entry.key));
    case SettingKind::kPrivacyMode:
      return base::Value(
          std::string(PrivacyModeValueName(privacy::GetGlobalMode(prefs))));
  }
  return base::Value();
}

// Writes one allowlisted preference. Returns nullopt on success, otherwise the
// finished error result the caller should return unchanged.
std::optional<ControlResult> WriteValue(const SettingEntry& entry,
                                        const base::Value& value,
                                        PrefService* prefs) {
  switch (entry.kind) {
    case SettingKind::kBoolean: {
      if (!value.is_bool()) {
        return ControlResult::Error("invalid_params",
                                    "value must be a boolean");
      }
      prefs->SetBoolean(entry.key, value.GetBool());
      return std::nullopt;
    }
    case SettingKind::kSidebarDensity: {
      if (!value.is_string()) {
        return ControlResult::Error(
            "invalid_params",
            "value must be compact, standard or comfortable");
      }
      const std::optional<appearance::SidebarDensity> density =
          ParseSidebarDensity(value.GetString());
      if (!density) {
        return ControlResult::Error(
            "invalid_params",
            "value must be compact, standard or comfortable");
      }
      prefs->SetInteger(entry.key, static_cast<int>(*density));
      return std::nullopt;
    }
    case SettingKind::kAutoHideDelayMs: {
      if (!value.is_int()) {
        return ControlResult::Error("invalid_params",
                                    "value must be an integer");
      }
      const int delay = value.GetInt();
      if (delay < appearance::kMinimumFloatingNavigationAutoHideDelayMs ||
          delay > appearance::kMaximumFloatingNavigationAutoHideDelayMs) {
        return ControlResult::Error(
            "invalid_params",
            "value must be between " +
                base::NumberToString(
                    appearance::kMinimumFloatingNavigationAutoHideDelayMs) +
                " and " +
                base::NumberToString(
                    appearance::kMaximumFloatingNavigationAutoHideDelayMs));
      }
      prefs->SetInteger(entry.key, delay);
      return std::nullopt;
    }
    case SettingKind::kPrivacyMode: {
      if (!value.is_string()) {
        return ControlResult::Error(
            "invalid_params", "value must be standard or more_protection");
      }
      const std::optional<privacy::PrivacyMode> mode =
          ParsePrivacyModeValue(value.GetString());
      if (!mode) {
        return ControlResult::Error(
            "unsupported",
            "privacy mode '" + value.GetString() +
                "' has no distinct product state; use standard or "
                "more_protection");
      }
      if (!privacy::SetGlobalMode(prefs, *mode)) {
        return ControlResult::Error(
            "conflict",
            "privacy mode is policy-controlled and was not changed");
      }
      return std::nullopt;
    }
  }
  return ControlResult::Error("internal", "unhandled setting kind");
}

}  // namespace

bool IsAllowedSettingKey(std::string_view key) {
  return FindEntry(key) != nullptr;
}

std::string_view PrivacyModeValueName(privacy::PrivacyMode mode) {
  switch (mode) {
    case privacy::PrivacyMode::kStrict:
      return "more_protection";
    case privacy::PrivacyMode::kChromiumCompatible:
      return "standard";
  }
  return "standard";
}

std::optional<privacy::PrivacyMode> ParsePrivacyModeValue(
    std::string_view value) {
  if (value == "standard") {
    return privacy::PrivacyMode::kChromiumCompatible;
  }
  if (value == "more_protection") {
    return privacy::PrivacyMode::kStrict;
  }
  // `max_compatibility` is published in the schema enum but the product has no
  // third state; mapping it onto `standard` would misreport what was applied.
  return std::nullopt;
}

ControlResult GetSetting(Profile* profile, const ControlParams& params) {
  const std::string* key = params.FindString("key");
  if (!key || key->empty()) {
    return ControlResult::Error("invalid_params", "key is required");
  }
  const SettingEntry* entry = FindEntry(*key);
  if (!entry) {
    return ControlResult::Error(
        kNotAllowed, "setting '" + *key + "' is not on the allowlist");
  }
  if (!profile || !profile->GetPrefs()) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  PrefService* prefs = profile->GetPrefs();
  if (!prefs->FindPreference(entry->key)) {
    return ControlResult::Error(
        "internal", "preference is not registered in this profile");
  }
  base::DictValue result;
  result.Set("key", entry->key);
  result.Set("value", ReadValue(*entry, *prefs));
  return ControlResult::Success(std::move(result));
}

ControlResult SetSetting(Profile* profile, const ControlParams& params) {
  const std::string* key = params.FindString("key");
  if (!key || key->empty()) {
    return ControlResult::Error("invalid_params", "key is required");
  }
  const SettingEntry* entry = FindEntry(*key);
  if (!entry) {
    return ControlResult::Error(
        kNotAllowed, "setting '" + *key + "' is not on the allowlist");
  }
  const base::Value* value = params.Find("value");
  if (!value) {
    return ControlResult::Error("invalid_params", "value is required");
  }
  if (!profile || !profile->GetPrefs()) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  PrefService* prefs = profile->GetPrefs();
  if (!prefs->FindPreference(entry->key)) {
    return ControlResult::Error(
        "internal", "preference is not registered in this profile");
  }
  if (!GateAllows(*entry, *prefs) || prefs->IsManagedPreference(entry->key)) {
    return ControlResult::Error(
        "conflict", "setting is controlled by policy and cannot be changed");
  }
  if (std::optional<ControlResult> failure =
          WriteValue(*entry, *value, prefs)) {
    return *std::move(failure);
  }
  base::DictValue result;
  result.Set("ok", true);
  result.Set("key", entry->key);
  result.Set("value", ReadValue(*entry, *prefs));
  return ControlResult::Success(std::move(result));
}

ControlResult GetOrSetPrivacyMode(Profile* profile,
                                  const ControlParams& params) {
  const base::Value* requested = params.Find("mode");
  if (requested && !requested->is_string()) {
    return ControlResult::Error("invalid_params", "mode must be a string");
  }
  std::optional<privacy::PrivacyMode> mode;
  if (requested) {
    mode = ParsePrivacyModeValue(requested->GetString());
    if (!mode) {
      return ControlResult::Error(
          "unsupported", "privacy mode '" + requested->GetString() +
                             "' has no distinct product state; use standard or "
                             "more_protection");
    }
  }
  if (!profile || !profile->GetPrefs()) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  PrefService* prefs = profile->GetPrefs();
  if (!prefs->FindPreference(privacy::kGlobalModePref)) {
    return ControlResult::Error(
        "internal", "privacy mode is not registered in this profile");
  }
  if (mode) {
    if (prefs->IsManagedPreference(privacy::kGlobalModePref)) {
      return ControlResult::Error(
          "conflict", "privacy mode is policy-controlled and was not changed");
    }
    if (!privacy::SetGlobalMode(prefs, *mode)) {
      return ControlResult::Error("conflict",
                                  "privacy mode could not be changed");
    }
  }
  base::DictValue result;
  result.Set("mode", PrivacyModeValueName(privacy::GetGlobalMode(*prefs)));
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control::settings_actions
