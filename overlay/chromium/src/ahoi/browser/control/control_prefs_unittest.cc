// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_prefs.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/run_loop.h"
#include "base/strings/string_split.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/values.h"
#include "build/build_config.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

bool StoreFails(const std::string&, const std::string&) {
  return false;
}

bool StoreSucceeds(const std::string&, const std::string&) {
  return true;
}

class ControlPrefsTest : public testing::Test {
 protected:
  void SetUp() override { RegisterProfilePrefs(prefs_.registry()); }
  void TearDown() override { SetTokenStoreForTesting(nullptr); }

  base::test::TaskEnvironment environment_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(ControlPrefsTest, CreateReportsAFailedKeychainWrite) {
  SetTokenStoreForTesting(&StoreFails);
  base::test::TestFuture<const std::string&, bool> stored;
  const std::string token = CreateControlToken(
      prefs_, "label", ScopeSet{Scope::kReadStructure}, stored.GetCallback());
  // The settings page still gets its one chance to show the token.
  EXPECT_FALSE(token.empty());
  EXPECT_FALSE(stored.Get<1>());
}

TEST_F(ControlPrefsTest, ARevokedUnstoredTokenLeavesNoHash) {
  // The start-up path of ControlService: nobody saw the token, so a failed
  // write has to take the hash with it.
  SetTokenStoreForTesting(&StoreFails);
  base::test::TestFuture<const std::string&, bool> stored;
  CreateControlToken(prefs_, "label", ScopeSet{Scope::kReadStructure},
                     stored.GetCallback());
  ASSERT_FALSE(stored.Get<1>());
  ASSERT_EQ(GetControlTokens(prefs_).size(), 1u);
  EXPECT_TRUE(RevokeControlToken(prefs_, stored.Get<0>()));
  EXPECT_TRUE(GetControlTokens(prefs_).empty());
}

TEST_F(ControlPrefsTest, ReportsAStoredToken) {
  SetTokenStoreForTesting(&StoreSucceeds);
  base::test::TestFuture<const std::string&, bool> stored;
  CreateControlToken(prefs_, "label", ScopeSet{Scope::kReadStructure},
                     stored.GetCallback());
  EXPECT_TRUE(stored.Get<1>());
}

// A background test instance (`--ahoi-background-test-mode`) gets its own
// control socket from its own data directory alone: the path never leaves the
// profile it belongs to, so two instances cannot meet on one socket.
TEST(ControlSocketPathTest, EachDataDirectoryHasItsOwnSocket) {
  const base::FilePath first_profile("/tmp/ahoi-test/a/Default");
  const base::FilePath second_profile("/tmp/ahoi-test/b/Default");
  const base::FilePath real_profile(
      "/Users/tester/Library/Application Support/AhoiBrowser/Default");

  const base::FilePath first = ControlSocketPath(first_profile);
  const base::FilePath second = ControlSocketPath(second_profile);
  const base::FilePath real = ControlSocketPath(real_profile);

  EXPECT_NE(first, second);
  EXPECT_NE(first, real);
  EXPECT_NE(second, real);
  EXPECT_EQ(first.DirName(), first_profile);
  EXPECT_EQ(second.DirName(), second_profile);
  EXPECT_EQ(first.BaseName().value(), kControlSocketFilename);
  EXPECT_EQ(second.BaseName().value(), kControlSocketFilename);
  // Another profile of the same instance is a different socket as well.
  EXPECT_NE(first,
            ControlSocketPath(base::FilePath("/tmp/ahoi-test/a/Profile 1")));
}

TEST(ControlAuditRecordTest, BoundsWhatAClientChose) {
  AuditRecord record;
  record.client = std::string(500, 'c');
  record.method = std::string(500, 'm');
  for (int i = 0; i < 100; ++i) {
    record.params.push_back(std::string(500, 'p'));
  }
  const std::string line = SerializeAuditRecord(record);
  std::optional<base::Value> parsed = base::JSONReader::Read(
      line, base::JSON_PARSE_RFC);
  ASSERT_TRUE(parsed && parsed->is_dict());
  const base::DictValue& entry = parsed->GetDict();
  EXPECT_EQ(entry.FindString("client")->size(), kMaxClientNameLength);
  EXPECT_EQ(entry.FindString("method")->size(), kMaxAuditNameBytes);
  const base::ListValue* params = entry.FindList("params");
  ASSERT_TRUE(params);
  ASSERT_EQ(params->size(), kMaxAuditParamNames);
  EXPECT_EQ((*params)[0].GetString().size(), kMaxAuditNameBytes);
}

TEST(ControlAuditRecordTest, CutsNamesOnACharacterBoundary) {
  AuditRecord record;
  record.method = std::string(kMaxAuditNameBytes - 1, 'm') + "\xC3\xA4";
  const std::string line = SerializeAuditRecord(record);
  std::optional<base::Value> parsed = base::JSONReader::Read(
      line, base::JSON_PARSE_RFC);
  ASSERT_TRUE(parsed && parsed->is_dict());
  EXPECT_EQ(*parsed->GetDict().FindString("method"),
            std::string(kMaxAuditNameBytes - 1, 'm'));
}

class ControlAuditLogTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(directory_.CreateUniqueTempDir()); }

  void Write(const std::string& method) {
    // A log per call is what a restart does: a new writer, an existing file.
    {
      ControlAuditLog log(directory_.GetPath());
      AuditRecord record;
      record.method = method;
      log.Record(std::move(record));
      environment_.RunUntilIdle();
    }
    // The old writer closes its file on its own sequence.
    environment_.RunUntilIdle();
  }

  std::vector<std::string> Lines() {
    std::string content;
    EXPECT_TRUE(base::ReadFileToString(path(), &content));
    return base::SplitString(content, "\n", base::KEEP_WHITESPACE,
                             base::SPLIT_WANT_NONEMPTY);
  }

  base::FilePath path() const {
    return ControlAuditLog::AuditPathForProfile(directory_.GetPath());
  }

  base::test::TaskEnvironment environment_;
  base::ScopedTempDir directory_;
};

// #92: unloading the profile destroyed the log on the UI thread, and with no
// write pending the writer's last reference closed the file there, which
// Chromium forbids (DCHECK in ScopedBlockingCall). The file must be closed on
// the writer sequence and keep the last record.
TEST_F(ControlAuditLogTest, ClosesTheFileOffTheDestroyingThread) {
  auto log = std::make_unique<ControlAuditLog>(directory_.GetPath());
  AuditRecord record;
  record.method = "window.list";
  log->Record(std::move(record));
  // Nothing is pending afterwards: the log holds the only reference.
  environment_.RunUntilIdle();
  {
    base::ScopedDisallowBlocking no_blocking_here;
    log.reset();
  }
  environment_.RunUntilIdle();
  const std::vector<std::string> lines = Lines();
  ASSERT_EQ(lines.size(), 1u);
  std::optional<base::Value> parsed =
      base::JSONReader::Read(lines[0], base::JSON_PARSE_RFC);
  ASSERT_TRUE(parsed && parsed->is_dict());
  EXPECT_EQ(*parsed->GetDict().FindString("method"), "window.list");
}

TEST_F(ControlAuditLogTest, ANewWriterContinuesTheExistingFile) {
  Write("first");
  Write("second");
  const std::vector<std::string> lines = Lines();
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_NE(lines[0].find("first"), std::string::npos);
  EXPECT_NE(lines[1].find("second"), std::string::npos);
}

#if BUILDFLAG(IS_POSIX)
TEST_F(ControlAuditLogTest, ANewWriterRestoresTheFileMode) {
  Write("first");
  ASSERT_TRUE(base::SetPosixFilePermissions(path(), 0644));
  Write("second");
  int mode = 0;
  ASSERT_TRUE(base::GetPosixFilePermissions(path(), &mode));
  EXPECT_EQ(mode, 0600);
}
#endif

}  // namespace
}  // namespace ahoi::control
