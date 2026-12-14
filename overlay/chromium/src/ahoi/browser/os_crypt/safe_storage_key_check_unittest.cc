// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/os_crypt/safe_storage_key_check.h"

#include <sys/stat.h>
#include <unistd.h>

#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::os_crypt {
namespace {

constexpr char kSecret[] = "b3duLXNlY3JldC0xMjM0NTY3";
constexpr char kOtherSecret[] = "b3RoZXItc2VjcmV0LTEyMzQ1";

class SafeStorageKeyCheckTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(temp_dir_.CreateUniqueTempDir()); }

  base::FilePath Dir() const { return temp_dir_.GetPath(); }
  base::FilePath RecordPath() const {
    return Dir().AppendASCII(kSafeStorageKeyCheckFilename);
  }
  std::string Record() const {
    std::string record;
    EXPECT_TRUE(base::ReadFileToString(RecordPath(), &record));
    return record;
  }
  SafeStorageKeyCheck Check(const char* secret, bool no_key_yet = false) {
    return CheckSafeStorageKey(Dir(), secret, no_key_yet);
  }

 private:
  base::ScopedTempDir temp_dir_;
};

// HMAC-SHA-256 of the label under the key "key", computed independently with
// `openssl dgst -sha256 -hmac key` over the label without a line end.
TEST_F(SafeStorageKeyCheckTest, ValueIsTheLabelledHmac) {
  EXPECT_EQ(
      "v1:d7365d98d33ef5579c1c94e865b8fa836757674ae1ad63c0606aedffa7b655bf",
      SafeStorageKeyCheckValue("key"));
}

TEST_F(SafeStorageKeyCheckTest, ValueNeverContainsTheSecret) {
  const std::string value = SafeStorageKeyCheckValue(kSecret);
  EXPECT_EQ(67u, value.size());
  EXPECT_EQ(std::string::npos, value.find(kSecret));
  EXPECT_NE(value, SafeStorageKeyCheckValue(kOtherSecret));
}

// A directory from before records existed.
TEST_F(SafeStorageKeyCheckTest, DirectoryWithoutRecordGetsOne) {
  EXPECT_EQ(SafeStorageKeyCheck::kRecorded, Check(kSecret));
  EXPECT_EQ(SafeStorageKeyCheckValue(kSecret) + "\n", Record());
}

TEST_F(SafeStorageKeyCheckTest, SameSecretMatches) {
  ASSERT_EQ(SafeStorageKeyCheck::kRecorded, Check(kSecret));
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kSecret));
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kSecret));
}

// The case the record exists for: nothing is written, so the directory keeps
// pointing at the secret its data was encrypted with.
TEST_F(SafeStorageKeyCheckTest, OtherSecretDiffersAndLeavesTheRecord) {
  ASSERT_EQ(SafeStorageKeyCheck::kRecorded, Check(kSecret));
  const std::string before = Record();

  EXPECT_EQ(SafeStorageKeyCheck::kDiffers, Check(kOtherSecret));
  EXPECT_EQ(before, Record());
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kSecret));
}

TEST_F(SafeStorageKeyCheckTest, RecordWithoutLineEndIsRead) {
  ASSERT_TRUE(base::WriteFile(RecordPath(), SafeStorageKeyCheckValue(kSecret)));
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kSecret));
  EXPECT_EQ(SafeStorageKeyCheck::kDiffers, Check(kOtherSecret));
}

// A record that says nothing usable is neither a match nor a mismatch, and
// it is not replaced by whatever secret the item holds now.
TEST_F(SafeStorageKeyCheckTest, UnusableRecordIsLeftAlone) {
  const std::string unusable_records[] = {
      std::string(),
      std::string("v1:"),
      std::string("v2:") + std::string(64, 'a'),
      std::string("v1:") + std::string(64, 'g'),
      std::string("v1:") + std::string(64, 'A'),
      std::string("v1:") + std::string(63, 'a'),
      std::string("v1:") + std::string(500, 'a'),
  };
  for (const std::string& unusable : unusable_records) {
    SCOPED_TRACE(unusable);
    ASSERT_TRUE(base::WriteFile(RecordPath(), unusable));
    EXPECT_EQ(SafeStorageKeyCheck::kUnverified, Check(kSecret));
    EXPECT_EQ(unusable, Record());
  }
}

TEST_F(SafeStorageKeyCheckTest, UnreadableRecordIsLeftAlone) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "root reads every file";
  }
  ASSERT_EQ(SafeStorageKeyCheck::kRecorded, Check(kSecret));
  ASSERT_EQ(0, chmod(RecordPath().value().c_str(), 0));

  EXPECT_EQ(SafeStorageKeyCheck::kUnverified, Check(kOtherSecret));

  ASSERT_EQ(0, chmod(RecordPath().value().c_str(), 0600));
  EXPECT_EQ(SafeStorageKeyCheckValue(kSecret) + "\n", Record());
}

// --- A directory that has not been given a key yet --------------------------

TEST_F(SafeStorageKeyCheckTest, DirectoryWithoutRecordIsNotPending) {
  EXPECT_FALSE(IsSafeStorageKeyPending(Dir()));
  EXPECT_FALSE(IsSafeStorageKeyPending(Dir().AppendASCII("gone")));
}

TEST_F(SafeStorageKeyCheckTest, MarkedDirectoryIsPendingUntilItsFirstKey) {
  MarkSafeStorageKeyPending(Dir());
  EXPECT_TRUE(IsSafeStorageKeyPending(Dir()));
  EXPECT_EQ("v1:none\n", Record());

  // What the guard does with the first secret of such a directory.
  EXPECT_EQ(SafeStorageKeyCheck::kRecorded,
            Check(kSecret, /*no_key_yet=*/true));
  EXPECT_FALSE(IsSafeStorageKeyPending(Dir()));
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kSecret));
  EXPECT_EQ(SafeStorageKeyCheck::kDiffers, Check(kOtherSecret));
}

// A directory without profile data: an older record describes nothing.
TEST_F(SafeStorageKeyCheckTest, MarkingReplacesAnOlderRecord) {
  ASSERT_EQ(SafeStorageKeyCheck::kRecorded, Check(kSecret));

  MarkSafeStorageKeyPending(Dir());
  EXPECT_TRUE(IsSafeStorageKeyPending(Dir()));
  EXPECT_EQ(SafeStorageKeyCheck::kRecorded,
            Check(kOtherSecret, /*no_key_yet=*/true));
  EXPECT_EQ(SafeStorageKeyCheck::kMatches, Check(kOtherSecret));
  EXPECT_EQ(SafeStorageKeyCheck::kDiffers, Check(kSecret));
}

TEST_F(SafeStorageKeyCheckTest, OnlyTheExactMarkerMeansPending) {
  const std::string not_pending[] = {
      std::string(),
      std::string("v1:non"),
      std::string("v1:none!"),
      std::string("v1:nonesuch and more"),
      std::string("v1:none\n\n\nmore"),
      SafeStorageKeyCheckValue(kSecret),
  };
  for (const std::string& contents : not_pending) {
    SCOPED_TRACE(contents);
    ASSERT_TRUE(base::WriteFile(RecordPath(), contents));
    EXPECT_FALSE(IsSafeStorageKeyPending(Dir()));
  }
  ASSERT_TRUE(base::WriteFile(RecordPath(), "v1:none"));
  EXPECT_TRUE(IsSafeStorageKeyPending(Dir()));
}

// A pending marker that was not passed to the check is no key record either.
TEST_F(SafeStorageKeyCheckTest, PendingMarkerIsNoKeyRecord) {
  MarkSafeStorageKeyPending(Dir());
  EXPECT_EQ(SafeStorageKeyCheck::kUnverified, Check(kSecret));
  EXPECT_TRUE(IsSafeStorageKeyPending(Dir()));
}

// The marker stays because the record cannot replace it: the secret must not
// be used, or the directory would later be allowed a new item over its data.
TEST_F(SafeStorageKeyCheckTest, PendingDirectoryThatCannotRecordIsRefused) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "root writes everywhere";
  }
  MarkSafeStorageKeyPending(Dir());
  ASSERT_EQ(0, chmod(Dir().value().c_str(), 0500));

  EXPECT_EQ(SafeStorageKeyCheck::kNotRecorded,
            Check(kSecret, /*no_key_yet=*/true));

  ASSERT_EQ(0, chmod(Dir().value().c_str(), 0700));
  EXPECT_TRUE(IsSafeStorageKeyPending(Dir()));
}

// Without a marker on disk nothing depends on the record: the secret is used.
TEST_F(SafeStorageKeyCheckTest, UnmarkedDirectoryThatCannotRecordIsUnverified) {
  EXPECT_EQ(SafeStorageKeyCheck::kUnverified,
            CheckSafeStorageKey(Dir().AppendASCII("gone"), kSecret,
                                /*no_key_yet=*/true));
  EXPECT_EQ(SafeStorageKeyCheck::kUnverified,
            CheckSafeStorageKey(Dir().AppendASCII("gone"), kSecret,
                                /*no_key_yet=*/false));
}

}  // namespace
}  // namespace ahoi::os_crypt
