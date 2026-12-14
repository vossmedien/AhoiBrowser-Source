// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_CHROMIUM_CHROMIUM_PROFILE_READER_H_
#define AHOI_BROWSER_IMPORTER_CHROMIUM_CHROMIUM_PROFILE_READER_H_

#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "components/user_data_importer/common/importer_url_row.h"

namespace ahoi::importer::chromium {

// Bookmarks of one Chromium-family profile directory (the local store and,
// for signed-in profiles, the account store), in the shape
// ProfileWriter expects: bookmark bar entries are `in_toolbar` and their path
// starts with the bar's own name; empty folders become folder entries.
// Only HTTP(S), FTP and file URLs are read. Never writes to `profile_dir`.
std::vector<user_data_importer::ImportedBookmarkEntry> ReadChromiumBookmarks(
    const base::FilePath& profile_dir);

// Visible HTTP(S) history rows, newest first and bounded. The History
// database, with its journal or WAL, is opened from a private temporary
// copy, so a running source browser and its lock are never touched.
std::vector<user_data_importer::ImporterURLRow> ReadChromiumHistory(
    const base::FilePath& profile_dir);

namespace internal {

inline constexpr size_t kMaxBookmarkEntries = 100'000;
inline constexpr size_t kMaxHistoryRows = 100'000;

std::vector<user_data_importer::ImportedBookmarkEntry> ParseChromiumBookmarks(
    std::string_view json);

}  // namespace internal

}  // namespace ahoi::importer::chromium

#endif  // AHOI_BROWSER_IMPORTER_CHROMIUM_CHROMIUM_PROFILE_READER_H_
