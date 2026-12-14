// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/chromium/browser_import_sources.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <utility>

#include "base/apple/foundation_util.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/posix/eintr_wrapper.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "components/user_data_importer/common/importer_type.h"

namespace ahoi::importer::chromium {

namespace {

constexpr auto kChromiumFamilyBrowsers = std::to_array<ChromiumFamilyBrowser>({
    {"com.google.Chrome", u"Google Chrome", "Google/Chrome"},
    {"com.brave.Browser", u"Brave", "BraveSoftware/Brave-Browser"},
    {"com.vivaldi.Vivaldi", u"Vivaldi", "Vivaldi"},
    {"com.microsoft.edgemac", u"Microsoft Edge", "Microsoft Edge"},
});

constexpr char kSafariBundleId[] = "com.apple.Safari";
constexpr auto kFirefoxBundleIds = std::to_array<std::string_view>(
    {"org.mozilla.firefox", "org.mozilla.firefoxdeveloperedition",
     "org.mozilla.nightly"});

// Local State is small; anything larger is not a profile registry.
constexpr int64_t kMaxLocalStateBytes = 8 * 1024 * 1024;
constexpr size_t kMaxProfiles = 64;
constexpr size_t kMaxProfileNameBytes = 256;

bool HasProfileOfType(
    const std::vector<user_data_importer::SourceProfile>& profiles,
    user_data_importer::ImporterType type) {
  return std::ranges::any_of(
      profiles, [type](const user_data_importer::SourceProfile& profile) {
        return profile.importer_type == type;
      });
}

// True when `path` can be opened for reading. A present but refused file
// sets `*blocked`.
bool IsReadable(const base::FilePath& path, bool* blocked) {
  if (internal::IsReadBlocked(path)) {
    *blocked = true;
    return false;
  }
  return base::PathExists(path) && !base::IsLink(path) &&
         !base::DirectoryExists(path);
}

bool IsSafeProfileDirectoryName(std::string_view name) {
  return !name.empty() && name.size() <= kMaxProfileNameBytes &&
         name != "." && name != ".." && base::IsStringUTF8(name) &&
         std::ranges::none_of(name, [](char c) {
           const unsigned char byte = static_cast<unsigned char>(c);
           return byte == '/' || byte < 0x20 || byte == 0x7f;
         });
}

// Profile directory names in the browser's own order: `profiles_order`
// first, then every other registered profile alphabetically.
std::vector<std::string> OrderedProfileDirectories(
    const base::DictValue& info_cache,
    const base::ListValue* profiles_order) {
  std::vector<std::string> ordered;
  std::set<std::string> seen;
  if (profiles_order) {
    for (const base::Value& entry : *profiles_order) {
      const std::string* name = entry.GetIfString();
      if (name && info_cache.FindDict(*name) && seen.insert(*name).second) {
        ordered.push_back(*name);
      }
    }
  }
  for (const auto [name, value] : info_cache) {
    if (value.is_dict() && seen.insert(name).second) {
      ordered.push_back(name);
    }
  }
  return ordered;
}

}  // namespace

base::span<const ChromiumFamilyBrowser> ChromiumFamilyBrowsers() {
  return kChromiumFamilyBrowsers;
}

BrowserImportSources::BrowserImportSources() = default;
BrowserImportSources::BrowserImportSources(BrowserImportSources&&) = default;
BrowserImportSources& BrowserImportSources::operator=(BrowserImportSources&&) =
    default;
BrowserImportSources::~BrowserImportSources() = default;

BrowserImportSources DetectBrowserImportSources(
    const std::string& locale,
    const std::vector<user_data_importer::SourceProfile>& standard_profiles) {
  return internal::DetectBrowserImportSourcesIn(
      base::apple::GetUserLibraryPath(),
      base::BindRepeating(&IsApplicationInstalled), locale, standard_profiles);
}

namespace internal {

bool IsReadBlocked(const base::FilePath& path) {
  const int fd =
      HANDLE_EINTR(open(path.value().c_str(), O_RDONLY | O_CLOEXEC));
  if (fd >= 0) {
    IGNORE_EINTR(close(fd));
    return false;
  }
  return errno == EPERM || errno == EACCES;
}

std::vector<user_data_importer::SourceProfile> ReadChromiumFamilyProfiles(
    const base::FilePath& user_data_dir,
    std::u16string_view browser_name,
    const std::string& locale,
    bool* data_blocked) {
  std::vector<std::pair<std::string, std::u16string>> candidates;
  std::optional<int64_t> size =
      base::GetFileSize(user_data_dir.Append("Local State"));
  std::string local_state;
  if (size.has_value() && *size <= kMaxLocalStateBytes &&
      base::ReadFileToString(user_data_dir.Append("Local State"),
                             &local_state)) {
    std::optional<base::DictValue> root =
        base::JSONReader::ReadDict(local_state, base::JSON_PARSE_RFC);
    const base::DictValue* profile = root ? root->FindDict("profile") : nullptr;
    const base::DictValue* info_cache =
        profile ? profile->FindDict("info_cache") : nullptr;
    if (info_cache) {
      for (const std::string& directory : OrderedProfileDirectories(
               *info_cache, profile->FindList("profiles_order"))) {
        const std::string* name =
            info_cache->FindDict(directory)->FindString("name");
        candidates.emplace_back(
            directory, name && base::IsStringUTF8(*name)
                           ? base::UTF8ToUTF16(*name)
                           : base::UTF8ToUTF16(directory));
      }
    }
  }
  // A browser that never wrote a profile registry still uses Default.
  if (candidates.empty()) {
    candidates.emplace_back("Default", u"Default");
  }

  std::vector<user_data_importer::SourceProfile> profiles;
  for (const auto& [directory, display_name] : candidates) {
    if (profiles.size() >= kMaxProfiles) {
      break;
    }
    if (!IsSafeProfileDirectoryName(directory)) {
      continue;
    }
    const base::FilePath profile_dir = user_data_dir.Append(directory);
    if (base::IsLink(profile_dir) || !base::DirectoryExists(profile_dir)) {
      continue;
    }
    // Offer a category only when its data can actually be read; present but
    // unreadable files mark the browser as blocked instead of promising an
    // import that would silently find nothing.
    uint16_t services = user_data_importer::NONE;
    for (const char* name : {"Bookmarks", "AccountBookmarks"}) {
      if (IsReadable(profile_dir.Append(name), data_blocked)) {
        services |= user_data_importer::FAVORITES;
      }
    }
    if (IsReadable(profile_dir.Append("History"), data_blocked)) {
      services |= user_data_importer::HISTORY;
    }
    if (services == user_data_importer::NONE) {
      continue;
    }
    user_data_importer::SourceProfile source;
    source.importer_name = std::u16string(browser_name);
    source.importer_type = user_data_importer::TYPE_CHROMIUM;
    source.source_path = profile_dir;
    source.profile = display_name;
    source.services_supported = services;
    source.locale = locale;
    profiles.push_back(std::move(source));
  }
  // Like Firefox: a single profile needs no disambiguating name.
  if (profiles.size() == 1) {
    profiles.front().profile.clear();
  }
  return profiles;
}

BrowserImportSources DetectBrowserImportSourcesIn(
    const base::FilePath& library_dir,
    const InstalledCallback& is_installed,
    const std::string& locale,
    const std::vector<user_data_importer::SourceProfile>& standard_profiles) {
  BrowserImportSources sources;
  const base::FilePath app_support = library_dir.Append("Application Support");

  if (!HasProfileOfType(standard_profiles, user_data_importer::TYPE_SAFARI) &&
      is_installed.Run(kSafariBundleId) &&
      IsReadBlocked(library_dir.Append("Safari").Append("Bookmarks.plist"))) {
    sources.blocked_browser_names.push_back(u"Safari");
  }
  if (!HasProfileOfType(standard_profiles, user_data_importer::TYPE_FIREFOX) &&
      std::ranges::any_of(kFirefoxBundleIds,
                          [&is_installed](std::string_view bundle_id) {
                            return is_installed.Run(bundle_id);
                          }) &&
      IsReadBlocked(app_support.Append("Firefox").Append("profiles.ini"))) {
    sources.blocked_browser_names.push_back(u"Mozilla Firefox");
  }

  for (const ChromiumFamilyBrowser& browser : kChromiumFamilyBrowsers) {
    if (!is_installed.Run(browser.bundle_id)) {
      continue;
    }
    const base::FilePath user_data_dir =
        app_support.Append(browser.user_data_dir);
    if (IsReadBlocked(user_data_dir.Append("Local State"))) {
      sources.blocked_browser_names.emplace_back(browser.name);
      continue;
    }
    bool data_blocked = false;
    std::vector<user_data_importer::SourceProfile> profiles =
        ReadChromiumFamilyProfiles(user_data_dir, browser.name, locale,
                                   &data_blocked);
    if (profiles.empty() && data_blocked) {
      sources.blocked_browser_names.emplace_back(browser.name);
      continue;
    }
    for (user_data_importer::SourceProfile& profile : profiles) {
      sources.profiles.push_back(std::move(profile));
    }
  }
  return sources;
}

}  // namespace internal

}  // namespace ahoi::importer::chromium
