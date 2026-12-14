// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/os_crypt/safe_storage_data_dir.h"

#include <sys/stat.h>
#include <unistd.h>

#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::os_crypt {
namespace {

class SafeStorageDataDirTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(temp_dir_.CreateUniqueTempDir()); }

  base::FilePath Root() const { return temp_dir_.GetPath(); }

  void Touch(const std::string& relative_path) {
    const base::FilePath path = Root().AppendASCII(relative_path);
    ASSERT_TRUE(base::CreateDirectory(path.DirName()));
    ASSERT_TRUE(base::WriteFile(path, "x"));
  }

 private:
  base::ScopedTempDir temp_dir_;
};

TEST_F(SafeStorageDataDirTest, MissingDirectoryHoldsNoData) {
  EXPECT_TRUE(HoldsNoProfileData(Root().AppendASCII("not-created-yet")));
}

TEST_F(SafeStorageDataDirTest, EmptyDirectoryHoldsNoData) {
  EXPECT_TRUE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, UnknownDirectoryCountsAsData) {
  EXPECT_FALSE(HoldsNoProfileData(base::FilePath()));
}

// What a first run has already written when the guard is installed: nothing
// of it was encrypted with a Safe Storage key.
TEST_F(SafeStorageDataDirTest, BrowserLevelFilesAreNotProfileData) {
  Touch("Local State");
  Touch("First Run");
  Touch("Last Version");
  Touch("Crashpad/settings.dat");
  Touch("component_crx_cache/metadata.json");
  ASSERT_TRUE(base::CreateDirectory(Root().AppendASCII("Default")));
  EXPECT_TRUE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, EveryProfileMarkerCountsAsData) {
  for (const char* marker :
       {"Preferences", "Secure Preferences", "Cookies", "Network/Cookies",
        "Login Data", "Login Data For Account", "Web Data"}) {
    SCOPED_TRACE(marker);
    base::ScopedTempDir data_dir;
    ASSERT_TRUE(data_dir.CreateUniqueTempDir());
    const base::FilePath file =
        data_dir.GetPath().AppendASCII("Default").AppendASCII(marker);
    ASSERT_TRUE(base::CreateDirectory(file.DirName()));
    ASSERT_TRUE(base::WriteFile(file, "x"));
    EXPECT_FALSE(HoldsNoProfileData(data_dir.GetPath()));
  }
}

TEST_F(SafeStorageDataDirTest, AnyProfileDirectoryNameCounts) {
  Touch("Profile 7/Login Data");
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

// A marker that exists only as a link without a target is not a clean "no".
TEST_F(SafeStorageDataDirTest, DanglingMarkerLinkCountsAsData) {
  ASSERT_TRUE(base::CreateDirectory(Root().AppendASCII("Default")));
  ASSERT_EQ(0, symlink("/nonexistent/ahoi-safe-storage-test",
                       Root()
                           .AppendASCII("Default")
                           .AppendASCII("Cookies")
                           .value()
                           .c_str()));
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, DanglingProfileLinkCountsAsData) {
  ASSERT_EQ(0, symlink("/nonexistent/ahoi-safe-storage-test",
                       Root().AppendASCII("Default").value().c_str()));
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

// The process singleton creates its links before the guard is installed, and
// the version link stays behind after a quit; none of them has a target.
TEST_F(SafeStorageDataDirTest, BrowserOwnedLinksAreNotProfileData) {
  Touch("Local State");
  for (const char* name : {"SingletonLock", "SingletonCookie",
                           "SingletonSocket", "RunningChromeVersion"}) {
    ASSERT_EQ(0, symlink("ahoi-test-host-4711",
                         Root().AppendASCII(name).value().c_str()));
  }
  EXPECT_TRUE(HoldsNoProfileData(Root()));

  Touch("Default/Cookies");
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

// Only a link of such a name is passed over. A directory of that name is
// examined like every other directory.
TEST_F(SafeStorageDataDirTest, DirectoryNamedLikeABrowserLinkIsExamined) {
  Touch("RunningChromeVersion/Preferences");
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, OtherDanglingTopLevelLinkCountsAsData) {
  ASSERT_EQ(0, symlink("/nonexistent/ahoi-safe-storage-test",
                       Root().AppendASCII("Profile 2").value().c_str()));
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, LinkedProfileDirectoryIsExamined) {
  base::ScopedTempDir elsewhere;
  ASSERT_TRUE(elsewhere.CreateUniqueTempDir());
  ASSERT_TRUE(
      base::WriteFile(elsewhere.GetPath().AppendASCII("Preferences"), "{}"));
  ASSERT_EQ(0, symlink(elsewhere.GetPath().value().c_str(),
                       Root().AppendASCII("Default").value().c_str()));
  EXPECT_FALSE(HoldsNoProfileData(Root()));
}

TEST_F(SafeStorageDataDirTest, UnlistableDirectoryCountsAsData) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "root lists every directory";
  }
  const base::FilePath locked = Root().AppendASCII("locked");
  ASSERT_TRUE(base::CreateDirectory(locked));
  ASSERT_EQ(0, chmod(locked.value().c_str(), 0));
  EXPECT_FALSE(HoldsNoProfileData(locked));
  ASSERT_EQ(0, chmod(locked.value().c_str(), 0700));
}

}  // namespace
}  // namespace ahoi::os_crypt
