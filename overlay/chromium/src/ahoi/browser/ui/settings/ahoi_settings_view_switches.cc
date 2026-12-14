// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>
#include <string_view>

#include "ahoi/browser/navigation/navigation_input_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

// The sidebar and navigation switches of the Ahoi settings page (#109, #110).
// The Space menu keeps only the five sidebar switches under "Ansicht ›"; the
// gesture and scroll switches live here alone. Both write the same Profile
// prefs, so a change from either place shows in the other without a reload.

namespace ahoi::settings {
namespace {

// The sidebar position is an enum pref; the page shows it as "on the right".
constexpr char kSidebarRightKey[] = "sidebarRight";

struct ViewSwitch {
  const char* key;
  const char* pref;
  // A settings iconset name for the row's leading icon.
  const char* icon;
  const char* de;
  const char* en;
};

constexpr ViewSwitch kSidebarSwitches[] = {
    {"bookmarkShelf", appearance::kSidebarBookmarkShelfVisiblePref,
     "cr:star-filled", "Lesezeichen in der Seitenleiste",
     "Bookmarks in the sidebar"},
    {"favorites", appearance::kSidebarFavoritesVisiblePref, "settings:sprint",
     "Schnelleinstiege", "Quick access"},
    {"unreadBadges", appearance::kSidebarUnreadBadgeEnabledPref,
     "settings:notification-add", "Ungelesen-Zahl am Tab",
     "Unread count on tabs"},
    {kSidebarRightKey, appearance::kSidebarPositionPref, "settings:web-asset",
     "Seitenleiste rechts", "Sidebar on the right"},
};

constexpr ViewSwitch kNavigationSwitches[] = {
    {"workspaceSwipe", navigation_input_prefs::kWorkspaceSwipeEnabled,
     "settings:touchpad-mouse", "Wischen wechselt den Workspace",
     "Swipe switches the Workspace"},
    {"cmdScroll", navigation_input_prefs::kCmdScrollEnabled,
     "settings:arrow-selector-tool", "⌘ und Scrollen wechselt den Tab",
     "⌘ and scroll switches the tab"},
    {"middleClick", navigation_input_prefs::kMiddleClickAutoscrollEnabled,
     "settings:arrow-selector-tool", "Mittelklick scrollt automatisch",
     "Middle-click scrolls automatically"},
    // #117 K4: off, closing a tab falls back to Chromium's neighbour choice.
    {"closeLastUsed", navigation_input_prefs::kCloseActivatesLastUsedTab,
     "settings:web-asset", "Schließen zeigt den zuletzt benutzten Tab",
     "Closing shows the last used tab"},
};

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

bool IsSidebarRight(const ViewSwitch& view_switch) {
  return std::string_view(view_switch.key) == kSidebarRightKey;
}

bool IsOn(const PrefService& prefs, const ViewSwitch& view_switch) {
  if (!prefs.FindPreference(view_switch.pref)) {
    return false;
  }
  if (IsSidebarRight(view_switch)) {
    return appearance::GetSidebarPosition(prefs) ==
           appearance::SidebarPosition::kRight;
  }
  if (view_switch.pref ==
      std::string_view(navigation_input_prefs::kMiddleClickAutoscrollEnabled)) {
    return navigation_input_prefs::IsMiddleClickAutoscrollEnabled(prefs);
  }
  return prefs.GetBoolean(view_switch.pref);
}

bool CanWrite(const PrefService* prefs, const ViewSwitch& view_switch) {
  if (!prefs || !prefs->FindPreference(view_switch.pref) ||
      prefs->IsManagedPreference(view_switch.pref)) {
    return false;
  }
  return !IsSidebarRight(view_switch) ||
         appearance::CanChangeSidebarPosition(*prefs);
}

template <size_t N>
base::DictValue Group(const PrefService* prefs,
                      std::string_view id,
                      std::string title,
                      const ViewSwitch (&switches)[N]) {
  base::ListValue rows;
  for (const ViewSwitch& view_switch : switches) {
    rows.Append(base::DictValue()
                    .Set("key", view_switch.key)
                    .Set("icon", view_switch.icon)
                    .Set("label", Text(view_switch.de, view_switch.en))
                    .Set("enabled", prefs && IsOn(*prefs, view_switch))
                    .Set("canChange", CanWrite(prefs, view_switch)));
  }
  return base::DictValue()
      .Set("id", id)
      .Set("title", std::move(title))
      .Set("switches", std::move(rows));
}

template <typename Visitor>
void ForEachSwitch(Visitor visitor) {
  for (const ViewSwitch& view_switch : kSidebarSwitches) {
    visitor(view_switch);
  }
  for (const ViewSwitch& view_switch : kNavigationSwitches) {
    visitor(view_switch);
  }
}

}  // namespace

base::DictValue AhoiSettingsHandler::BuildViewSwitchStatus() const {
  const PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  base::ListValue groups;
  groups.Append(Group(prefs, "sidebar", Text("Seitenleiste", "Sidebar"),
                      kSidebarSwitches));
  groups.Append(Group(prefs, "navigation",
                      Text("Gesten und Scrollen", "Gestures and scrolling"),
                      kNavigationSwitches));
  return base::DictValue().Set("groups", std::move(groups));
}

void AhoiSettingsHandler::PushViewSwitchStatus() {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-view-switches-changed",
                    base::Value(BuildViewSwitchStatus()));
}

void AhoiSettingsHandler::HandleGetViewSwitches(const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (profile_ && !view_switch_pref_registrar_.prefs()) {
    view_switch_pref_registrar_.Init(profile_->GetPrefs());
    ForEachSwitch([this](const ViewSwitch& view_switch) {
      if (profile_->GetPrefs()->FindPreference(view_switch.pref)) {
        view_switch_pref_registrar_.Add(
            view_switch.pref,
            base::BindRepeating(&AhoiSettingsHandler::PushViewSwitchStatus,
                                base::Unretained(this)));
      }
    });
  }
  ResolveJavascriptCallback(args.front(), base::Value(BuildViewSwitchStatus()));
}

void AhoiSettingsHandler::HandleSetViewSwitch(const base::ListValue& args) {
  if (args.empty() || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  if (args.size() == 3u && args[1].is_string() && args[2].is_bool() &&
      profile_) {
    PrefService* prefs = profile_->GetPrefs();
    const bool on = args[2].GetBool();
    ForEachSwitch([&](const ViewSwitch& view_switch) {
      if (args[1].GetString() != view_switch.key ||
          !CanWrite(prefs, view_switch)) {
        return;
      }
      if (IsSidebarRight(view_switch)) {
        appearance::SetSidebarPosition(*prefs,
                                       on ? appearance::SidebarPosition::kRight
                                          : appearance::SidebarPosition::kLeft);
      } else {
        prefs->SetBoolean(view_switch.pref, on);
      }
    });
  }
  // Always answers with the stored state, so a refused write snaps back.
  ResolveJavascriptCallback(args.front(), base::Value(BuildViewSwitchStatus()));
}

}  // namespace ahoi::settings
