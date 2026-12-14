// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/background_test_mode.h"

#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>

#include <algorithm>
#include <optional>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"

namespace ahoi {
namespace {

// Chromium's own switch; spelled out because //chrome/common is not a
// dependency of this pure target.
constexpr char kUserDataDirSwitch[] = "user-data-dir";

// Highest level that keeps its own slot in the lowered band. AppKit's levels
// in use end at the screen saver level (1000); anything above shares the top
// slot directly below the normal level.
constexpr long kHighestDistinctLevel = 2000;

struct FileIdentity {
  dev_t device;
  ino_t inode;
};

// stat() follows symbolic links, and both sides of a firmlink report the same
// device and inode.
std::optional<FileIdentity> IdentityOf(const base::FilePath& path) {
  struct stat info;
  if (stat(path.value().c_str(), &info) != 0) {
    return std::nullopt;
  }
  return FileIdentity{info.st_dev, info.st_ino};
}

// `path` with every symbolic link resolved. A tail that does not exist yet
// stays as written below its resolved existing ancestor, so the ancestors of
// the result are the directories the path really lies in.
base::FilePath ResolveOnDisk(const base::FilePath& path) {
  std::vector<base::FilePath> missing;
  base::FilePath current = path;
  while (true) {
    char resolved[PATH_MAX];
    if (realpath(current.value().c_str(), resolved)) {
      base::FilePath result(resolved);
      for (auto name = missing.rbegin(); name != missing.rend(); ++name) {
        result = result.Append(*name);
      }
      return result;
    }
    const base::FilePath parent = current.DirName();
    if (parent == current) {
      return path;
    }
    missing.push_back(current.BaseName());
    current = parent;
  }
}

// True when `path` or one of its ancestors is the object `target`. `path` is
// walked as written, so the caller passes a resolved path.
bool SelfOrAncestorIs(const base::FilePath& path, const FileIdentity& target) {
  base::FilePath current = path;
  while (true) {
    const std::optional<FileIdentity> identity = IdentityOf(current);
    if (identity && identity->device == target.device &&
        identity->inode == target.inode) {
      return true;
    }
    const base::FilePath parent = current.DirName();
    if (parent == current) {
      return false;
    }
    current = parent;
  }
}

}  // namespace

BackgroundTestMode EvaluateBackgroundTestMode(
    const base::CommandLine& command_line,
    const base::FilePath& default_user_data_dir) {
  if (!command_line.HasSwitch(kBackgroundTestModeSwitch)) {
    return BackgroundTestMode::kNotRequested;
  }
  const base::FilePath data_dir =
      command_line.GetSwitchValuePath(kUserDataDirSwitch)
          .StripTrailingSeparators();
  if (data_dir.empty()) {
    return BackgroundTestMode::kIgnoredWithoutDataDir;
  }
  if (!data_dir.IsAbsolute() || data_dir.ReferencesParent()) {
    return BackgroundTestMode::kIgnoredRelativeDataDir;
  }
  if (!IsSeparateFromDefaultDataDir(data_dir, default_user_data_dir)) {
    return BackgroundTestMode::kIgnoredDefaultDataDir;
  }
  return BackgroundTestMode::kActive;
}

bool IsSeparateFromDefaultDataDir(const base::FilePath& data_dir,
                                  const base::FilePath& default_user_data_dir) {
  // An unknown default cannot be told apart from the test directory, so the
  // answer is "not separate" rather than a risk for the real profile.
  if (data_dir.empty() || default_user_data_dir.empty()) {
    return false;
  }
  const std::vector<base::FilePath::StringType> data =
      data_dir.StripTrailingSeparators().GetComponents();
  const std::vector<base::FilePath::StringType> standard =
      default_user_data_dir.StripTrailingSeparators().GetComponents();
  // Equal, ancestor and descendant all mean: the shorter path is a prefix of
  // the longer one.
  const size_t shared = std::min(data.size(), standard.size());
  for (size_t index = 0; index < shared; ++index) {
    if (!base::FilePath::CompareEqualIgnoreCase(data[index],
                                                standard[index])) {
      return true;
    }
  }
  return false;
}

bool OverlapsOnDisk(const base::FilePath& data_dir,
                    const base::FilePath& protected_dir) {
  if (data_dir.empty() || protected_dir.empty()) {
    return true;
  }
  const std::optional<FileIdentity> data = IdentityOf(data_dir);
  if (!data) {
    return true;
  }
  // Links are resolved first: a link into a subdirectory has the protected
  // directory among the ancestors of its target, not of its own name.
  const base::FilePath resolved_data = ResolveOnDisk(data_dir);
  const base::FilePath resolved_protected = ResolveOnDisk(protected_dir);
  // The same directory, or the protected one lies inside the data directory.
  if (SelfOrAncestorIs(resolved_protected, *data)) {
    return true;
  }
  // The data directory lies inside the protected one. A protected directory
  // that does not exist cannot contain an existing data directory.
  const std::optional<FileIdentity> guarded = IdentityOf(resolved_protected);
  return guarded && SelfOrAncestorIs(resolved_data, *guarded);
}

std::string_view BackgroundTestModeIgnoredReason(BackgroundTestMode mode) {
  switch (mode) {
    case BackgroundTestMode::kNotRequested:
    case BackgroundTestMode::kActive:
      return {};
    case BackgroundTestMode::kIgnoredWithoutDataDir:
      return "no --user-data-dir names a test data directory";
    case BackgroundTestMode::kIgnoredRelativeDataDir:
      return "--user-data-dir is not an absolute path without \"..\"";
    case BackgroundTestMode::kIgnoredDefaultDataDir:
      return "--user-data-dir is, contains or lies inside the default data "
             "directory";
  }
  return {};
}

long BackgroundTestWindowLevel(long requested_level) {
  if (requested_level < 0) {
    return requested_level;
  }
  return std::min(requested_level, kHighestDistinctLevel) -
         (kHighestDistinctLevel + 1);
}

}  // namespace ahoi
