// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/chromium/browser_import_sources.h"

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "components/user_data_importer/common/importer_type.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::importer::chromium {

namespace {

using internal::DetectBrowserImportSourcesIn;
using internal::InstalledCallback;

InstalledCallback InstalledSet(std::set<std::string> bundle_ids) {
  return base::BindRepeating(
      [](const std::set<std::string>& ids, std::string_view id) {
        return ids.contains(std::string(id));
      },
      std::move(bundle_ids));
}

class BrowserImportSourcesTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(library_.CreateUniqueTempDir()); }

  base::FilePath AppSupport(std::string_view relative) {
    return library_.GetPath().Append("Application Support").Append(relative);
  }

  void WriteFile(const base::FilePath& path, std::string_view content) {
    ASSERT_TRUE(base::CreateDirectory(path.DirName()));
    ASSERT_TRUE(base::WriteFile(path, content));
  }

  // A file the current user cannot open models macOS privacy protection.
  void WriteUnreadable(const base::FilePath& path) {
    WriteFile(path, "x");
    ASSERT_TRUE(base::SetPosixFilePermissions(path, 0));
  }

  base::ScopedTempDir library_;
};

TEST_F(BrowserImportSourcesTest, ListsChromiumProfilesInBrowserOrder) {
  const base::FilePath chrome = AppSupport("Google/Chrome");
  WriteFile(chrome.Append("Local State"), R"json({"profile": {
      "info_cache": {"Default": {"name": "Personal"},
                     "Profile 2": {"name": "Work"},
                     "Profile 3": {"name": "Empty"},
                     "../escape": {"name": "Bad"}},
      "profiles_order": ["Profile 2", "Default"]}})json");
  WriteFile(chrome.Append("Default").Append("Bookmarks"), "{}");
  WriteFile(chrome.Append("Default").Append("History"), "");
  WriteFile(chrome.Append("Profile 2").Append("History"), "");
  ASSERT_TRUE(base::CreateDirectory(chrome.Append("Profile 3")));

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet({"com.google.Chrome"}), "de", {});

  EXPECT_TRUE(sources.blocked_browser_names.empty());
  ASSERT_EQ(2u, sources.profiles.size());
  EXPECT_EQ(u"Google Chrome", sources.profiles[0].importer_name);
  EXPECT_EQ(u"Work", sources.profiles[0].profile);
  EXPECT_EQ(user_data_importer::TYPE_CHROMIUM,
            sources.profiles[0].importer_type);
  EXPECT_EQ(user_data_importer::HISTORY,
            sources.profiles[0].services_supported);
  EXPECT_EQ(u"Personal", sources.profiles[1].profile);
  EXPECT_EQ(user_data_importer::HISTORY | user_data_importer::FAVORITES,
            sources.profiles[1].services_supported);
  EXPECT_EQ(chrome.Append("Default"), sources.profiles[1].source_path);
  EXPECT_EQ("de", sources.profiles[1].locale);
}

TEST_F(BrowserImportSourcesTest, SingleProfileNeedsNoName) {
  const base::FilePath brave = AppSupport("BraveSoftware/Brave-Browser");
  WriteFile(brave.Append("Default").Append("Bookmarks"), "{}");

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet({"com.brave.Browser"}), "de", {});

  ASSERT_EQ(1u, sources.profiles.size());
  EXPECT_EQ(u"Brave", sources.profiles[0].importer_name);
  EXPECT_TRUE(sources.profiles[0].profile.empty());
}

// Profile files that hold data AhoiBrowser never imports from these browsers.
constexpr const char* kNeverImportedFiles[] = {
    "Login Data",   // passwords
    "Login Data For Account",
    "Cookies",
    "Web Data",     // form data, payment methods, search engines
    "Preferences",  // settings, extension state
    "Secure Preferences",
};

// The import scope is the same for all four browsers: bookmarks and history,
// whatever else the profile holds.
TEST_F(BrowserImportSourcesTest, EveryBrowserOffersOnlyBookmarksAndHistory) {
  std::set<std::string> installed;
  for (const ChromiumFamilyBrowser& browser : ChromiumFamilyBrowsers()) {
    installed.emplace(browser.bundle_id);
    const base::FilePath profile =
        AppSupport(browser.user_data_dir).Append("Default");
    WriteFile(profile.Append("Bookmarks"), "{}");
    WriteFile(profile.Append("History"), "");
    for (const char* name : kNeverImportedFiles) {
      WriteFile(profile.Append(name), "x");
    }
  }

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet(std::move(installed)), "de", {});

  EXPECT_TRUE(sources.blocked_browser_names.empty());
  ASSERT_EQ(4u, ChromiumFamilyBrowsers().size());
  ASSERT_EQ(4u, sources.profiles.size());
  for (size_t i = 0; i < sources.profiles.size(); ++i) {
    const user_data_importer::SourceProfile& profile = sources.profiles[i];
    EXPECT_EQ(ChromiumFamilyBrowsers()[i].name, profile.importer_name);
    EXPECT_EQ(user_data_importer::TYPE_CHROMIUM, profile.importer_type);
    EXPECT_EQ(user_data_importer::FAVORITES | user_data_importer::HISTORY,
              profile.services_supported)
        << base::UTF16ToUTF8(profile.importer_name);
  }
}

// A profile with passwords, cookies and form data but neither bookmarks nor
// history is no import source at all, and it is not reported as blocked.
TEST_F(BrowserImportSourcesTest, PasswordsCookiesAndFormDataAreNeverOffered) {
  std::set<std::string> installed;
  for (const ChromiumFamilyBrowser& browser : ChromiumFamilyBrowsers()) {
    installed.emplace(browser.bundle_id);
    const base::FilePath profile =
        AppSupport(browser.user_data_dir).Append("Default");
    for (const char* name : kNeverImportedFiles) {
      WriteFile(profile.Append(name), "x");
    }
  }

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet(std::move(installed)), "de", {});

  EXPECT_TRUE(sources.profiles.empty());
  EXPECT_TRUE(sources.blocked_browser_names.empty());
}

TEST_F(BrowserImportSourcesTest, UninstalledBrowsersAreIgnored) {
  WriteFile(AppSupport("Vivaldi").Append("Default").Append("History"), "");
  WriteUnreadable(AppSupport("Google/Chrome").Append("Local State"));

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet({}), "de", {});

  EXPECT_TRUE(sources.profiles.empty());
  EXPECT_TRUE(sources.blocked_browser_names.empty());
}

TEST_F(BrowserImportSourcesTest, ReportsInstalledButBlockedBrowsers) {
  WriteUnreadable(library_.GetPath().Append("Safari").Append(
      "Bookmarks.plist"));
  WriteUnreadable(AppSupport("Firefox").Append("profiles.ini"));
  WriteUnreadable(AppSupport("Vivaldi").Append("Local State"));

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(),
      InstalledSet({"com.apple.Safari", "org.mozilla.firefox",
                    "com.vivaldi.Vivaldi"}),
      "de", {});

  EXPECT_TRUE(sources.profiles.empty());
  EXPECT_EQ(std::vector<std::u16string>(
                {u"Safari", u"Mozilla Firefox", u"Vivaldi"}),
            sources.blocked_browser_names);
}

TEST_F(BrowserImportSourcesTest, UnreadableProfileDataBlocksTheBrowser) {
  const base::FilePath chrome = AppSupport("Google/Chrome");
  WriteFile(chrome.Append("Local State"), "{}");
  WriteUnreadable(chrome.Append("Default").Append("Bookmarks"));

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet({"com.google.Chrome"}), "de", {});

  EXPECT_TRUE(sources.profiles.empty());
  EXPECT_EQ(std::vector<std::u16string>({u"Google Chrome"}),
            sources.blocked_browser_names);
}

TEST_F(BrowserImportSourcesTest, DetectedStandardSourcesAreNotBlocked) {
  WriteUnreadable(library_.GetPath().Append("Safari").Append(
      "Bookmarks.plist"));
  user_data_importer::SourceProfile safari;
  safari.importer_type = user_data_importer::TYPE_SAFARI;

  const BrowserImportSources sources = DetectBrowserImportSourcesIn(
      library_.GetPath(), InstalledSet({"com.apple.Safari"}), "de", {safari});

  EXPECT_TRUE(sources.blocked_browser_names.empty());
}

TEST(BrowserImportSourcesFileTest, ReadBlockedNeedsAnExistingFile) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().Append("f");
  EXPECT_FALSE(internal::IsReadBlocked(file));
  ASSERT_TRUE(base::WriteFile(file, "x"));
  EXPECT_FALSE(internal::IsReadBlocked(file));
  ASSERT_TRUE(base::SetPosixFilePermissions(file, 0));
  EXPECT_TRUE(internal::IsReadBlocked(file));
}

}  // namespace

}  // namespace ahoi::importer::chromium
