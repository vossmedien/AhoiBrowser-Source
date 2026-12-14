// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/appearance_prefs.h"

#include <algorithm>
#include <set>

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"
#include "ahoi/browser/ui/appearance/sidebar_density.h"
#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_MAC)
#include "base/mac/mac_util.h"
#endif
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sync_preferences/pref_service_syncable.h"

namespace ahoi::appearance {

namespace {

bool GlassEnabledByDefault() {
#if BUILDFLAG(IS_MAC)
  return base::mac::MacOSMajorVersion() >= 26;
#else
  return false;
#endif
}

}  // namespace

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  // The persisted user preference defaults on for the native macOS 26 target.
  // Runtime availability remains independently gated by Chromium's native
  // GlassFrame feature and macOS version, so older/other platforms resolve to
  // the fully opaque fallback even if a migrated profile contains `true`.
  registry->RegisterBooleanPref(kGlassEnabledPref, GlassEnabledByDefault());
  // Page-aware chrome is part of Ahoi's product identity rather than an
  // experimental opt-in. Existing explicit user choices remain authoritative,
  // while profiles that never touched the setting now receive the subtle,
  // contrast-gated theme/favicon tint by default.
  registry->RegisterBooleanPref(kSidebarPageTintEnabledPref, true);
  // Chromium's syncable bookmark-bar pref defaults to NTP-only. Ahoi's
  // existing shelf is always visible, so preserve that behavior locally.
  registry->RegisterBooleanPref(kSidebarBookmarkShelfVisiblePref, true);
  registry->RegisterBooleanPref(kSidebarFavoritesVisiblePref, true);
  registry->RegisterDictionaryPref(kSidebarFavoritesPref);
  registry->RegisterBooleanPref(kSidebarUnreadBadgeEnabledPref, false);
  registry->RegisterIntegerPref(kSidebarDensityPref,
                                static_cast<int>(SidebarDensity::kStandard));
  registry->RegisterIntegerPref(kSidebarPositionPref,
                                static_cast<int>(SidebarPosition::kLeft));
  registry->RegisterBooleanPref(kFloatingNavigationAutoHideEnabledPref, true);
  registry->RegisterBooleanPref(kFloatingNavigationRevealNotchEnabledPref,
                                true);
  registry->RegisterIntegerPref(kFloatingNavigationAutoHideDelayMsPref,
                                kDefaultFloatingNavigationAutoHideDelayMs);
  // Local only: the motion's cost belongs to the device (#120).
  registry->RegisterIntegerPref(kBackgroundMotionPref,
                                static_cast<int>(kDefaultBackgroundMotion));
}

bool IsGlassEnabled(const PrefService& prefs) {
  return prefs.FindPreference(kGlassEnabledPref) &&
         prefs.GetBoolean(kGlassEnabledPref);
}

bool IsSidebarPageTintEnabled(const PrefService& prefs) {
  return prefs.FindPreference(kSidebarPageTintEnabledPref) &&
         prefs.GetBoolean(kSidebarPageTintEnabledPref);
}

bool IsSidebarBookmarkShelfVisible(const PrefService& prefs) {
  const auto* native = prefs.FindPreference(bookmarks::prefs::kShowBookmarkBar);
  if (native && native->IsManaged()) {
    return prefs.GetBoolean(bookmarks::prefs::kShowBookmarkBar);
  }
  return !prefs.FindPreference(kSidebarBookmarkShelfVisiblePref) ||
         prefs.GetBoolean(kSidebarBookmarkShelfVisiblePref);
}

bool CanToggleSidebarBookmarkShelf(const PrefService& prefs) {
  const auto* native = prefs.FindPreference(bookmarks::prefs::kShowBookmarkBar);
  const auto* local = prefs.FindPreference(kSidebarBookmarkShelfVisiblePref);
  return local && local->IsUserModifiable() && !(native && native->IsManaged());
}

bool IsSidebarFavoritesVisible(const PrefService& prefs) {
  return !prefs.FindPreference(kSidebarFavoritesVisiblePref) ||
         prefs.GetBoolean(kSidebarFavoritesVisiblePref);
}

bool CanToggleSidebarFavorites(const PrefService& prefs) {
  const auto* pref = prefs.FindPreference(kSidebarFavoritesVisiblePref);
  return pref && pref->IsUserModifiable();
}

bool IsSidebarUnreadBadgeEnabled(const PrefService& prefs) {
  return prefs.FindPreference(kSidebarUnreadBadgeEnabledPref) &&
         prefs.GetBoolean(kSidebarUnreadBadgeEnabledPref);
}

bool CanToggleSidebarUnreadBadge(const PrefService& prefs) {
  const auto* pref = prefs.FindPreference(kSidebarUnreadBadgeEnabledPref);
  return pref && pref->IsUserModifiable();
}

std::vector<base::Uuid> GetSidebarFavorites(const PrefService& prefs,
                                            const base::Uuid& workspace_id) {
  std::vector<base::Uuid> result;
  if (!workspace_id.is_valid() ||
      !prefs.FindPreference(kSidebarFavoritesPref)) {
    return result;
  }
  const auto* list = prefs.GetDict(kSidebarFavoritesPref)
                         .FindList(workspace_id.AsLowercaseString());
  if (!list) {
    return result;
  }
  std::set<base::Uuid> seen;
  for (const auto& value : *list) {
    const auto* text = value.GetIfString();
    const base::Uuid id =
        text ? base::Uuid::ParseLowercase(*text) : base::Uuid();
    if (id.is_valid() && seen.insert(id).second) {
      result.push_back(id);
    }
  }
  return result;
}

bool SetSidebarFavorites(PrefService& prefs,
                         const base::Uuid& workspace_id,
                         const std::vector<base::Uuid>& node_ids) {
  const auto* pref = prefs.FindPreference(kSidebarFavoritesPref);
  if (!workspace_id.is_valid() || !pref || !pref->IsUserModifiable()) {
    return false;
  }
  base::ListValue list;
  std::set<base::Uuid> seen;
  for (const auto& id : node_ids) {
    if (!id.is_valid() || !seen.insert(id).second) {
      return false;
    }
    list.Append(id.AsLowercaseString());
  }
  ScopedDictPrefUpdate update(&prefs, kSidebarFavoritesPref);
  update->Set(workspace_id.AsLowercaseString(), std::move(list));
  return true;
}

FloatingNavigationPreferences GetFloatingNavigationPreferences(
    const PrefService& prefs) {
  FloatingNavigationPreferences result;
  if (prefs.FindPreference(kFloatingNavigationAutoHideEnabledPref)) {
    result.auto_hide_enabled =
        prefs.GetBoolean(kFloatingNavigationAutoHideEnabledPref);
  }
  if (prefs.FindPreference(kFloatingNavigationRevealNotchEnabledPref)) {
    result.reveal_notch_enabled =
        prefs.GetBoolean(kFloatingNavigationRevealNotchEnabledPref);
  }
  if (prefs.FindPreference(kFloatingNavigationAutoHideDelayMsPref)) {
    result.auto_hide_delay = base::Milliseconds(
        std::clamp(prefs.GetInteger(kFloatingNavigationAutoHideDelayMsPref),
                   kMinimumFloatingNavigationAutoHideDelayMs,
                   kMaximumFloatingNavigationAutoHideDelayMs));
  }
  return result;
}

}  // namespace ahoi::appearance
