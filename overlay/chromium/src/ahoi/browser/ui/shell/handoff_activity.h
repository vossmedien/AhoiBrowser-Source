// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_H_
#define AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_H_

#include <optional>
#include <string>

#include "base/uuid.h"
#include "url/gurl.h"

// Handoff from Ahoi Mobile to the Mac (#69 K5), contract version 1 (issue
// comment of 18 November 2026; sender: apps/AhoiMobile/Sources/AhoiMobileCore/
// MobileSystemIntegrationBinding.swift, MobileSystemHandoff). Pure rules, so
// they are unit-testable; the AppKit half is handoff_activity_mac.h.
namespace ahoi::handoff {

// Declared in NSUserActivityTypes of the iOS app and of the Mac app
// (chrome/app/app-Info.plist, patch 0281).
inline constexpr char kTabActivityType[] = "example.ahoibrowser.handoff.tab";
inline constexpr int kTabContractVersion = 1;

// What an incoming NSUserActivity carries, already reduced to typed values:
// a userInfo entry of the wrong type is absent here.
struct TabActivity {
  std::string activity_type;
  GURL webpage_url;
  std::optional<int> version;               // userInfo["v"]
  std::optional<std::string> url;           // userInfo["url"]
  std::optional<std::string> workspace_id;  // userInfo["workspaceID"]
};

// The tab to open: a validated web URL and, only as a hint, the Workspace the
// tab belonged to on the iPhone.
struct TabTarget {
  GURL url;
  std::optional<base::Uuid> workspace_hint;

  bool operator==(const TabTarget&) const = default;
};

// The external-link check (ahoi::navigation::IsRoutableUrl: valid http(s)
// with a host), and no user name or password.
bool IsHandoffWebUrl(const GURL& url);

// nullopt for another activity type or without a valid web URL. Version 1
// opens userInfo["url"], which must match webpageURL when that is present,
// and keeps a lowercase-UUID workspaceID as hint. Any other or a missing
// version uses webpageURL alone, without a hint.
std::optional<TabTarget> ResolveTabActivity(const TabActivity& activity);

}  // namespace ahoi::handoff

#endif  // AHOI_BROWSER_UI_SHELL_HANDOFF_ACTIVITY_H_
