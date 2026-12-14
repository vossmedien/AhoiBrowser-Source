// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The marker probe follows ArdiaCore's ac_safe_storage.mm (Copyright 2026
// Mantra Patel, Apache-2.0); see docs/THIRD_PARTY_REVIEW.md.
//
// Herkunft des übernommenen Teils (Ideen, keine Codezeilen aus ARDIA):
//   Projekt:   ARDIA, https://github.com/mantrakp04/ardia
//   Commit:    c3878ecda687f64ca08dcd02049f2793c62fe09b
//   Pfad:      engine/ardiacore/src/ardia/core/ac_safe_storage.mm
//   Lizenz:    SPDX-License-Identifier: Apache-2.0
//   Copyright: Copyright 2026 Mantra Patel
// Siehe NOTICE im Repository-Root und docs/THIRD_PARTY_REVIEW.md.

#include "ahoi/browser/os_crypt/safe_storage_data_dir.h"

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include "base/files/file_path.h"

namespace ahoi::os_crypt {
namespace {

// Files of a profile directory that exist once the profile was used. The
// names are those of chrome::kPreferencesFilename, kSecurePreferencesFilename,
// kCookieFilename (directly and under kNetworkDataDirname),
// password_manager::kLoginDataForProfileFileName,
// kLoginDataForAccountFileName and kWebDataFilename.
constexpr auto kProfileDataMarkers = std::to_array<std::string_view>({
    "Preferences",
    "Secure Preferences",
    "Cookies",
    "Network/Cookies",
    "Login Data",
    "Login Data For Account",
    "Web Data",
});

// True only for a clean "no such entry". Any other failure leaves the
// question open and counts as existing data.
bool IsCertainlyAbsent(const std::string& path) {
  struct stat info;
  return lstat(path.c_str(), &info) != 0 && errno == ENOENT;
}

// Links that the browser itself keeps in the data directory and that have no
// target by design. The process singleton of this very start has created its
// three before the guard is installed: `SingletonLock` points at
// "<host>-<pid>", `SingletonCookie` at a number, `SingletonSocket` at a socket
// that is gone after a crash. `RunningChromeVersion` points at a version
// string and stays behind after a normal quit. The names are those of
// chrome::kSingletonLockFilename, kSingletonCookieFilename,
// kSingletonSocketFilename and app_mode::kRunningChromeVersionSymlinkName.
// Only a symbolic link of such a name is passed over; anything else of that
// name stays a doubt.
constexpr auto kBrowserOwnedLinks = std::to_array<std::string_view>({
    "SingletonLock",
    "SingletonCookie",
    "SingletonSocket",
    "RunningChromeVersion",
});

bool IsBrowserOwnedLink(std::string_view name, const std::string& path) {
  if (std::ranges::find(kBrowserOwnedLinks, name) ==
      kBrowserOwnedLinks.end()) {
    return false;
  }
  struct stat info;
  return lstat(path.c_str(), &info) == 0 && S_ISLNK(info.st_mode);
}

bool ProfileDirHoldsNoData(const std::string& profile_dir) {
  return std::ranges::all_of(kProfileDataMarkers,
                             [&profile_dir](std::string_view marker) {
                               std::string path = profile_dir;
                               path.append("/").append(marker);
                               return IsCertainlyAbsent(path);
                             });
}

}  // namespace

bool HoldsNoProfileData(const base::FilePath& user_data_dir) {
  if (user_data_dir.empty()) {
    return false;
  }
  const std::string root = user_data_dir.value();
  if (IsCertainlyAbsent(root)) {
    return true;
  }

  DIR* dir = opendir(root.c_str());
  if (!dir) {
    return false;
  }
  bool holds_no_data = true;
  while (holds_no_data) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (!entry) {
      // The end of the directory leaves errno untouched; an error sets it.
      holds_no_data = errno == 0;
      break;
    }
    const std::string_view name(entry->d_name);
    if (name == "." || name == "..") {
      continue;
    }
    std::string path = root;
    path.append("/").append(name);
    struct stat info;
    if (stat(path.c_str(), &info) == 0) {
      if (S_ISDIR(info.st_mode)) {
        holds_no_data = ProfileDirHoldsNoData(path);
      }
    } else if (IsCertainlyAbsent(path)) {
      // Gone since it was listed: the temporary file of a write in progress.
      continue;
    } else if (!IsBrowserOwnedLink(name, path)) {
      // A link without a target, or an entry that cannot be examined.
      holds_no_data = false;
    }
  }
  closedir(dir);
  return holds_no_data;
}

}  // namespace ahoi::os_crypt
