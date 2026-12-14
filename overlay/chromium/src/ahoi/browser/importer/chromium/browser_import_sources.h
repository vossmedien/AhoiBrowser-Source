// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_CHROMIUM_BROWSER_IMPORT_SOURCES_H_
#define AHOI_BROWSER_IMPORTER_CHROMIUM_BROWSER_IMPORT_SOURCES_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "components/user_data_importer/common/importer_data_types.h"

namespace ahoi::importer::chromium {

// A Chromium-family browser whose profiles AhoiBrowser imports.
struct ChromiumFamilyBrowser {
  std::string_view bundle_id;
  std::u16string_view name;
  // User data directory below ~/Library/Application Support.
  std::string_view user_data_dir;
};

// Google Chrome, Brave, Vivaldi and Microsoft Edge.
base::span<const ChromiumFamilyBrowser> ChromiumFamilyBrowsers();

struct BrowserImportSources {
  BrowserImportSources();
  BrowserImportSources(BrowserImportSources&&);
  BrowserImportSources& operator=(BrowserImportSources&&);
  ~BrowserImportSources();

  // Importable Chromium-family profiles (TYPE_CHROMIUM).
  std::vector<user_data_importer::SourceProfile> profiles;
  // Installed browsers whose data macOS privacy protection does not let
  // AhoiBrowser read. Chromium's own Safari/Firefox detection silently finds
  // nothing in that case.
  std::vector<std::u16string> blocked_browser_names;
};

// Blocking. `standard_profiles` are the Safari/Firefox profiles Chromium's
// own detection already found.
BrowserImportSources DetectBrowserImportSources(
    const std::string& locale,
    const std::vector<user_data_importer::SourceProfile>& standard_profiles);

// True when an application with `bundle_id` is registered with Launch
// Services. Presence alone never grants any data access.
bool IsApplicationInstalled(std::string_view bundle_id);

namespace internal {

using InstalledCallback = base::RepeatingCallback<bool(std::string_view)>;

BrowserImportSources DetectBrowserImportSourcesIn(
    const base::FilePath& library_dir,
    const InstalledCallback& is_installed,
    const std::string& locale,
    const std::vector<user_data_importer::SourceProfile>& standard_profiles);

// True when `path` exists but opening it for reading is refused, which is
// how macOS privacy protection presents another app's data.
bool IsReadBlocked(const base::FilePath& path);

// Profiles listed in `user_data_dir`/Local State with readable Bookmarks or
// History, in the browser's own profile order. Sets `*data_blocked` when a
// present profile file cannot be read.
std::vector<user_data_importer::SourceProfile> ReadChromiumFamilyProfiles(
    const base::FilePath& user_data_dir,
    std::u16string_view browser_name,
    const std::string& locale,
    bool* data_blocked);

}  // namespace internal

}  // namespace ahoi::importer::chromium

#endif  // AHOI_BROWSER_IMPORTER_CHROMIUM_BROWSER_IMPORT_SOURCES_H_
