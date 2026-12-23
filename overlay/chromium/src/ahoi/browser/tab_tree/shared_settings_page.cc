// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/tab_tree/shared_settings_page.h"

#include <array>

#include "base/strings/strcat.h"
#include "url/gurl.h"

namespace ahoi::tab_tree {
namespace {

struct Entry {
  SharedSettingsPage page;
  std::string_view path;
  // Shared between versions, so never change or translate it.
  std::u16string_view title;
};

constexpr auto kPages = std::to_array<Entry>({
    {SharedSettingsPage::kHome, "/", u"Settings"},
    {SharedSettingsPage::kAppearance, "/appearance", u"Settings: Appearance"},
    {SharedSettingsPage::kSearchEngine, "/search", u"Settings: Search engine"},
    {SharedSettingsPage::kAhoi, "/ahoi", u"Settings: AhoiBrowser"},
});

const Entry& EntryFor(SharedSettingsPage page) {
  for (const Entry& entry : kPages) {
    if (entry.page == page) {
      return entry;
    }
  }
  return kPages.front();
}

}  // namespace

std::optional<SharedSettingsPage> SettingsPageForUrl(const GURL& url) {
  if (!url.SchemeIs("chrome") || url.host() != "settings") {
    return std::nullopt;
  }
  for (const Entry& entry : kPages) {
    if (url.path() == entry.path) {
      return entry.page;
    }
  }
  return SharedSettingsPage::kHome;
}

std::u16string_view SharedSettingsPageTitle(SharedSettingsPage page) {
  return EntryFor(page).title;
}

std::optional<SharedSettingsPage> SettingsPageForSharedTitle(
    std::u16string_view title) {
  for (const Entry& entry : kPages) {
    if (title == entry.title) {
      return entry.page;
    }
  }
  return std::nullopt;
}

GURL SettingsPageUrl(SharedSettingsPage page) {
  return GURL(base::StrCat({"chrome://settings", EntryFor(page).path}));
}

}  // namespace ahoi::tab_tree
