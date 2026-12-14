// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/background_test_mode.h"

#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

constexpr char kDefaultDataDir[] =
    "/Users/tester/Library/Application Support/AhoiBrowser";

BackgroundTestMode Evaluate(const base::CommandLine& command_line) {
  return EvaluateBackgroundTestMode(command_line,
                                    base::FilePath(kDefaultDataDir));
}

base::CommandLine CommandLineWithSwitch() {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitch(kBackgroundTestModeSwitch);
  return command_line;
}

base::CommandLine CommandLineWithDataDir(const std::string& data_dir) {
  base::CommandLine command_line = CommandLineWithSwitch();
  command_line.AppendSwitchPath("user-data-dir", base::FilePath(data_dir));
  return command_line;
}

TEST(BackgroundTestModeTest, AnOrdinaryStartIsNotAffected) {
  base::CommandLine plain(base::CommandLine::NO_PROGRAM);
  EXPECT_EQ(BackgroundTestMode::kNotRequested, Evaluate(plain));

  // A test data directory alone is an ordinary start as well: without the
  // switch nothing changes.
  base::CommandLine with_data_dir(base::CommandLine::NO_PROGRAM);
  with_data_dir.AppendSwitchPath("user-data-dir",
                                 base::FilePath("/tmp/ahoi-test/a"));
  EXPECT_EQ(BackgroundTestMode::kNotRequested, Evaluate(with_data_dir));
}

// The rule never reads the build type, so this is the release build's
// behaviour too: the switch without an explicit test data directory is inert.
TEST(BackgroundTestModeTest, TheSwitchAloneIsInertInEveryBuild) {
  EXPECT_EQ(BackgroundTestMode::kIgnoredWithoutDataDir,
            Evaluate(CommandLineWithSwitch()));

  base::CommandLine empty_value = CommandLineWithSwitch();
  empty_value.AppendSwitchASCII("user-data-dir", "");
  EXPECT_EQ(BackgroundTestMode::kIgnoredWithoutDataDir, Evaluate(empty_value));
}

TEST(BackgroundTestModeTest, AnExplicitTestDataDirActivatesTheMode) {
  EXPECT_EQ(BackgroundTestMode::kActive,
            Evaluate(CommandLineWithDataDir("/tmp/ahoi-test/a")));
  EXPECT_EQ(BackgroundTestMode::kActive,
            Evaluate(CommandLineWithDataDir("/tmp/ahoi-test/a/")));
  // A sibling of the default directory is a different directory.
  EXPECT_EQ(BackgroundTestMode::kActive,
            Evaluate(CommandLineWithDataDir(
                "/Users/tester/Library/Application Support/AhoiBrowser Test")));
}

TEST(BackgroundTestModeTest, ARelativeOrClimbingDataDirIsIgnored) {
  EXPECT_EQ(BackgroundTestMode::kIgnoredRelativeDataDir,
            Evaluate(CommandLineWithDataDir("ahoi-test/a")));
  EXPECT_EQ(BackgroundTestMode::kIgnoredRelativeDataDir,
            Evaluate(CommandLineWithDataDir(
                "/tmp/ahoi-test/../../Users/tester/Library/"
                "Application Support/AhoiBrowser")));
}

TEST(BackgroundTestModeTest, TheRealProfileNeverQualifies) {
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir(kDefaultDataDir)));
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir(std::string(kDefaultDataDir) +
                                            "/")));
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir(std::string(kDefaultDataDir) +
                                            "/Default")));
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir("/Users/tester/Library")));
}

// The default macOS volume ignores case, so a different spelling is still the
// real profile.
TEST(BackgroundTestModeTest, ADifferentSpellingOfTheRealProfileIsIgnored) {
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir(
                "/users/tester/library/application support/ahoibrowser")));
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            Evaluate(CommandLineWithDataDir(
                "/USERS/tester/Library/Application Support/AhoiBrowser/"
                "Default")));
}

TEST(BackgroundTestModeTest, SeparationIsDecidedByWholeComponents) {
  const base::FilePath standard(kDefaultDataDir);
  EXPECT_TRUE(IsSeparateFromDefaultDataDir(base::FilePath("/tmp/ahoi-test/a"),
                                           standard));
  EXPECT_TRUE(IsSeparateFromDefaultDataDir(
      base::FilePath(std::string(kDefaultDataDir) + "-test"), standard));
  EXPECT_FALSE(IsSeparateFromDefaultDataDir(standard, standard));
  EXPECT_FALSE(IsSeparateFromDefaultDataDir(base::FilePath("/"), standard));
  EXPECT_FALSE(IsSeparateFromDefaultDataDir(base::FilePath(), standard));
  EXPECT_FALSE(IsSeparateFromDefaultDataDir(base::FilePath("/tmp/ahoi-test/a"),
                                            base::FilePath()));
}

TEST(BackgroundTestModeTest, AnUnknownDefaultDirectoryKeepsTheModeOff) {
  EXPECT_EQ(BackgroundTestMode::kIgnoredDefaultDataDir,
            EvaluateBackgroundTestMode(
                CommandLineWithDataDir("/tmp/ahoi-test/a"), base::FilePath()));
}

TEST(BackgroundTestModeTest, SeparateDirectoriesDoNotOverlapOnDisk) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath real_profile = temp.GetPath().Append("profile");
  const base::FilePath test_dir = temp.GetPath().Append("test");
  ASSERT_TRUE(base::CreateDirectory(real_profile));
  ASSERT_TRUE(base::CreateDirectory(test_dir));

  EXPECT_FALSE(OverlapsOnDisk(test_dir, real_profile));
  // A protected directory that does not exist yet is no obstacle either.
  EXPECT_FALSE(OverlapsOnDisk(test_dir, temp.GetPath().Append("absent")));

  EXPECT_TRUE(OverlapsOnDisk(real_profile, real_profile));
  EXPECT_TRUE(OverlapsOnDisk(temp.GetPath(), real_profile));
  const base::FilePath inside = real_profile.Append("inside");
  ASSERT_TRUE(base::CreateDirectory(inside));
  EXPECT_TRUE(OverlapsOnDisk(inside, real_profile));
}

// The lexical rule sees an unrelated path here; the identity on disk does not.
TEST(BackgroundTestModeTest, ASymbolicLinkIntoTheRealProfileOverlapsOnDisk) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath real_profile = temp.GetPath().Append("profile");
  ASSERT_TRUE(base::CreateDirectory(real_profile));
  const base::FilePath link = temp.GetPath().Append("link");
  ASSERT_TRUE(base::CreateSymbolicLink(real_profile, link));
  ASSERT_TRUE(IsSeparateFromDefaultDataDir(link, real_profile));

  EXPECT_TRUE(OverlapsOnDisk(link, real_profile));
  const base::FilePath through_link = link.Append("sub");
  ASSERT_TRUE(base::CreateDirectory(through_link));
  EXPECT_TRUE(OverlapsOnDisk(through_link, real_profile));

  // A link to the parent of the real profile contains it.
  const base::FilePath parent_link = temp.GetPath().Append("parent-link");
  ASSERT_TRUE(base::CreateSymbolicLink(temp.GetPath(), parent_link));
  EXPECT_TRUE(OverlapsOnDisk(parent_link, real_profile));
  // And it still contains a protected directory that does not exist yet.
  EXPECT_TRUE(OverlapsOnDisk(parent_link, temp.GetPath().Append("absent")));
}

// The protected directory is an ancestor of the link's target only, never of
// the link's own name.
TEST(BackgroundTestModeTest, ASymbolicLinkBelowTheRealProfileOverlapsOnDisk) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath real_profile = temp.GetPath().Append("profile");
  const base::FilePath deep = real_profile.Append("Default").Append("Cache");
  ASSERT_TRUE(base::CreateDirectory(deep));
  const base::FilePath elsewhere = temp.GetPath().Append("elsewhere");
  ASSERT_TRUE(base::CreateDirectory(elsewhere));
  const base::FilePath link = elsewhere.Append("link");
  ASSERT_TRUE(base::CreateSymbolicLink(deep, link));

  EXPECT_TRUE(OverlapsOnDisk(link, real_profile));
  // A second link in front of the first changes nothing.
  const base::FilePath chained = elsewhere.Append("chained");
  ASSERT_TRUE(base::CreateSymbolicLink(link, chained));
  EXPECT_TRUE(OverlapsOnDisk(chained, real_profile));
  // The directory next to the links is still a separate one.
  EXPECT_FALSE(OverlapsOnDisk(elsewhere, real_profile));
}

// The protected path itself may run through a link, as a moved Application
// Support directory does.
TEST(BackgroundTestModeTest, ALinkedProtectedPathIsFollowedToItsTarget) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath volume = temp.GetPath().Append("volume");
  const base::FilePath support = volume.Append("support");
  ASSERT_TRUE(base::CreateDirectory(support));
  const base::FilePath support_link = temp.GetPath().Append("support-link");
  ASSERT_TRUE(base::CreateSymbolicLink(support, support_link));
  const base::FilePath other = temp.GetPath().Append("other");
  ASSERT_TRUE(base::CreateDirectory(other));

  // The product directory does not exist yet; its place is still protected.
  const base::FilePath absent_profile = support_link.Append("AhoiBrowser");
  EXPECT_TRUE(OverlapsOnDisk(volume, absent_profile));
  EXPECT_TRUE(OverlapsOnDisk(support, absent_profile));
  EXPECT_FALSE(OverlapsOnDisk(other, absent_profile));

  const base::FilePath real_profile = support.Append("AhoiBrowser");
  ASSERT_TRUE(base::CreateDirectory(real_profile));
  EXPECT_TRUE(OverlapsOnDisk(volume, absent_profile));
  EXPECT_TRUE(OverlapsOnDisk(real_profile, absent_profile));
  EXPECT_FALSE(OverlapsOnDisk(other, absent_profile));
}

// Nothing can be compared for a directory that is not there, so the answer
// protects the real data.
TEST(BackgroundTestModeTest, AMissingOrUnnamedDataDirectoryCountsAsOverlap) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath real_profile = temp.GetPath().Append("profile");
  ASSERT_TRUE(base::CreateDirectory(real_profile));

  EXPECT_TRUE(OverlapsOnDisk(temp.GetPath().Append("absent"), real_profile));
  EXPECT_TRUE(OverlapsOnDisk(base::FilePath(), real_profile));
  EXPECT_TRUE(OverlapsOnDisk(real_profile, base::FilePath()));
}

TEST(BackgroundTestModeTest, OnlyIgnoredRequestsCarryAReason) {
  EXPECT_TRUE(
      BackgroundTestModeIgnoredReason(BackgroundTestMode::kNotRequested)
          .empty());
  EXPECT_TRUE(
      BackgroundTestModeIgnoredReason(BackgroundTestMode::kActive).empty());
  for (BackgroundTestMode mode :
       {BackgroundTestMode::kIgnoredWithoutDataDir,
        BackgroundTestMode::kIgnoredRelativeDataDir,
        BackgroundTestMode::kIgnoredDefaultDataDir}) {
    EXPECT_FALSE(BackgroundTestModeIgnoredReason(mode).empty());
  }
}

TEST(BackgroundTestModeTest, EveryWindowLevelEndsBelowTheNormalLevel) {
  // AppKit: normal 0, floating 3, modal panel 8, status 25, pop-up menu 101,
  // screen saver 1000.
  for (long level : {0L, 3L, 8L, 25L, 101L, 1000L, 2000L, 2147483631L}) {
    EXPECT_LT(BackgroundTestWindowLevel(level), 0) << level;
  }
}

TEST(BackgroundTestModeTest, LoweredWindowLevelsKeepTheirOrder) {
  EXPECT_LT(BackgroundTestWindowLevel(0), BackgroundTestWindowLevel(3));
  EXPECT_LT(BackgroundTestWindowLevel(3), BackgroundTestWindowLevel(101));
  EXPECT_LT(BackgroundTestWindowLevel(101), BackgroundTestWindowLevel(1000));
  // Above the band's ceiling the levels share the top slot.
  EXPECT_EQ(BackgroundTestWindowLevel(2000), BackgroundTestWindowLevel(5000));
  EXPECT_EQ(-1, BackgroundTestWindowLevel(5000));
}

TEST(BackgroundTestModeTest, LoweringIsIdempotent) {
  for (long level : {0L, 3L, 101L, 1000L, 5000L}) {
    const long lowered = BackgroundTestWindowLevel(level);
    EXPECT_EQ(lowered, BackgroundTestWindowLevel(lowered)) << level;
  }
  // A level that was already below the normal one is left alone.
  EXPECT_EQ(-20, BackgroundTestWindowLevel(-20));
}

}  // namespace
}  // namespace ahoi
