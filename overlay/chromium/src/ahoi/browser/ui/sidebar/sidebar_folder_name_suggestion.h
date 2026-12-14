// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FOLDER_NAME_SUGGESTION_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FOLDER_NAME_SUGGESTION_H_

#include <string>
#include <vector>

namespace ahoi::sidebar {

// A page a new folder is created around.
struct FolderNamePage {
  std::u16string title;
  // Lower-case host of the page's address; empty for a page without one.
  std::string host;
};

// Suggests the name a new folder around `pages` starts with. The suggestion is
// read from the page titles and hosts alone: nothing is fetched and no model
// is asked. In this order:
//   1. a title part most pages share, such as "vossmedien/ahoi" in
//      "Issues · vossmedien/ahoi · GitHub" and "Pull requests ·
//      vossmedien/ahoi · GitHub", or "IMDb" in "Dune (2021) – IMDb";
//   2. the host all pages share, without "www.";
//   3. a word most titles share, such as "Lissabon".
// "Most" is more than half of the titles and at least two. A leading unread
// count such as "(3)" is not part of a title. Returns an empty string for
// fewer than two pages or when they have nothing in common; the caller then
// keeps its default name.
std::u16string SuggestFolderName(const std::vector<FolderNamePage>& pages);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FOLDER_NAME_SUGGESTION_H_
