// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_SETTINGS_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_SETTINGS_ACTIONS_H_

#include <optional>
#include <string_view>

#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/privacy/privacy_mode_service.h"

class Profile;

namespace ahoi::control::settings_actions {

// WP-08 of docs/design/2026-10-29-mcp-control-surface.md: `settings.get`,
// `settings.set` and `privacy.mode` as UI-free free functions.
//
// The control surface never reaches arbitrary preferences. The allowlist below
// is the complete set of product preferences a client may read or write; every
// other key answers `not_allowed`, exactly as the tool summaries in
// schemas/control-tools.json require. Writes go through the same PrefService and
// the same product setters the settings UI uses, so a value is effective
// immediately and the existing pref observers refresh every window.
//
// Revision and scope are server state: the handlers neither read nor emit them
// (AC-06, AC-11). `not_allowed` is named by the tool summaries but missing from
// the published `errorCodes` catalog (docs/CONTROL.md gap 3); the tool summary
// is the narrower contract, so the literal code is used here.
inline constexpr char kSettingGlassEnabled[] =
    "ahoi.appearance.glass_enabled";
inline constexpr char kSettingSidebarPageTintEnabled[] =
    "ahoi.appearance.sidebar_page_tint_enabled";
inline constexpr char kSettingSidebarBookmarkShelfVisible[] =
    "ahoi.appearance.bookmark_shelf_visible";
inline constexpr char kSettingSidebarFavoritesVisible[] =
    "ahoi.appearance.favorites_visible";
inline constexpr char kSettingSidebarDensity[] =
    "ahoi.appearance.sidebar_density";
inline constexpr char kSettingFloatingNavigationAutoHideEnabled[] =
    "ahoi.navigation.floating_auto_hide_enabled";
inline constexpr char kSettingFloatingNavigationRevealNotchEnabled[] =
    "ahoi.navigation.floating_reveal_notch_enabled";
inline constexpr char kSettingFloatingNavigationAutoHideDelayMs[] =
    "ahoi.navigation.floating_auto_hide_delay_ms";
inline constexpr char kSettingPrivacyMode[] = "ahoi.privacy.global_mode";

// True only for the keys above.
bool IsAllowedSettingKey(std::string_view key);

// The schema's privacy vocabulary. `standard` is Ahoi's compatible default,
// `more_protection` is the strict third-party-cookie mode. `max_compatibility`
// is published in the schema enum but has no distinct product state; parsing it
// returns nullopt so the caller can answer `unsupported` instead of silently
// storing a different mode.
std::string_view PrivacyModeValueName(privacy::PrivacyMode mode);
std::optional<privacy::PrivacyMode> ParsePrivacyModeValue(
    std::string_view value);

// `settings.get {key}` -> `{key, value}`.
ControlResult GetSetting(Profile* profile, const ControlParams& params);

// `settings.set {key, value}` -> `{ok, key, value}`. The value must match the
// allowlisted preference's type and range; a policy-controlled preference
// answers `conflict` and stays unchanged.
ControlResult SetSetting(Profile* profile, const ControlParams& params);

// `privacy.mode {mode?}` -> `{mode}`. Reads without `mode`, sets with it, using
// privacy::SetGlobalMode() — the same preference the privacy bubble writes.
ControlResult GetOrSetPrivacyMode(Profile* profile,
                                  const ControlParams& params);

}  // namespace ahoi::control::settings_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_SETTINGS_ACTIONS_H_
