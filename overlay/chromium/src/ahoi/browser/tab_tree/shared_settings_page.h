// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TAB_TREE_SHARED_SETTINGS_PAGE_H_
#define AHOI_BROWSER_TAB_TREE_SHARED_SETTINGS_PAGE_H_

#include <optional>
#include <string>
#include <string_view>

class GURL;

namespace ahoi::tab_tree {

// Settings pages another device may open by name in its own profile. Only the
// name is shared, in the title of the local-only page, so older versions show
// it as plain text. An address, a search text or a value is never shared.
enum class SharedSettingsPage {
  kHome,
  kAppearance,
  kSearchEngine,
  kAhoi,
};

// Nothing for a page outside the settings. A settings page without a name of
// its own counts as the home page.
std::optional<SharedSettingsPage> SettingsPageForUrl(const GURL& url);

std::u16string_view SharedSettingsPageTitle(SharedSettingsPage page);
std::optional<SharedSettingsPage> SettingsPageForSharedTitle(
    std::u16string_view title);
GURL SettingsPageUrl(SharedSettingsPage page);

}  // namespace ahoi::tab_tree

#endif  // AHOI_BROWSER_TAB_TREE_SHARED_SETTINGS_PAGE_H_
