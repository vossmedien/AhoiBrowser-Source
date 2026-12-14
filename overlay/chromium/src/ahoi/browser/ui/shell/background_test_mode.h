// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_H_
#define AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_H_

#include <string_view>

namespace base {
class CommandLine;
class FilePath;
}  // namespace base

namespace ahoi {

// `--ahoi-background-test-mode`: a test instance that never takes the focus and
// keeps its windows below every other application's windows, so agents can
// drive several instances next to the user's work (docs/TESTING.md).
//
// The switch alone does nothing. It only takes effect together with an explicit
// `--user-data-dir` that is a throwaway test directory, which also gives the
// instance its own control socket (`<data dir>/<profile>/control.sock`). The
// rule is the same in every build and never reads the build type, so a release
// build cannot enter the mode on the user's real profile either.
inline constexpr char kBackgroundTestModeSwitch[] = "ahoi-background-test-mode";

enum class BackgroundTestMode {
  // The switch is absent: an ordinary start.
  kNotRequested,
  // The switch is present and the data directory qualifies.
  kActive,
  // The switch is present but ignored; the start stays an ordinary one.
  kIgnoredWithoutDataDir,
  kIgnoredRelativeDataDir,
  kIgnoredDefaultDataDir,
};

// Pure evaluation of the browser process's command line.
// `default_user_data_dir` is the directory the product uses without
// `--user-data-dir`; a test directory must be absolute, free of `..` and
// separate from that directory (see below).
BackgroundTestMode EvaluateBackgroundTestMode(
    const base::CommandLine& command_line,
    const base::FilePath& default_user_data_dir);

// True when `data_dir` is neither `default_user_data_dir` nor one of its
// ancestors or descendants. Path components are compared without regard to
// case because the default macOS volume is case-insensitive; an empty path on
// either side is never separate. Lexical only: OverlapsOnDisk below answers
// for the directory as it lies on disk.
bool IsSeparateFromDefaultDataDir(const base::FilePath& data_dir,
                                  const base::FilePath& default_user_data_dir);

// True when `data_dir` is, contains or lies inside `protected_dir` on disk.
// Resolves the symbolic links of both paths and then compares file-system
// identity (device and inode) along their ancestors, so a symbolic link at any
// depth, a firmlink (`/System/Volumes/Data/...`), letter case or Unicode
// normalisation cannot hide an overlap the lexical check misses. A component
// that does not exist yet is skipped and its existing ancestors still count.
// `data_dir` itself must exist: a directory that cannot be examined is reported
// as overlapping, so the answer errs on the side of the protected data. Reads
// the file system.
bool OverlapsOnDisk(const base::FilePath& data_dir,
                    const base::FilePath& protected_dir);

// Why a requested mode was ignored, for the log. Empty for kNotRequested and
// kActive.
std::string_view BackgroundTestModeIgnoredReason(BackgroundTestMode mode);

// The window level a test instance uses instead of `requested_level`. Every
// level from the normal one upwards moves into a band below the normal level,
// so the instance's windows stay under all other applications' windows while
// their order among themselves (window < floating panel < menu) is kept.
// Levels that are already negative are returned unchanged, which makes the
// mapping idempotent. The values are AppKit window levels; the type is a plain
// integer so the mapping is testable without AppKit.
long BackgroundTestWindowLevel(long requested_level);

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_H_
