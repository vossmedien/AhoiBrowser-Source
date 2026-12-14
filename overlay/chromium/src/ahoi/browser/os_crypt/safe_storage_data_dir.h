// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_DATA_DIR_H_
#define AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_DATA_DIR_H_

namespace base {
class FilePath;
}

namespace ahoi::os_crypt {

// True only when `user_data_dir` certainly holds no profile data that an
// earlier Safe Storage key could have encrypted: the directory does not exist,
// or none of its subdirectories contains a preferences, cookie, login or web
// data file. Every doubt answers false: an empty path, a directory that cannot
// be listed, an entry that cannot be examined, a link without a target. The
// one exception are the links that the browser itself keeps in the directory
// and that have no target by design: those of the process singleton, which
// this start has already created, and `RunningChromeVersion`.
//
// `Local State` is deliberately not a marker. It holds nothing that the Safe
// Storage key encrypts on macOS, and the running browser may already have
// written it by the time the guard is installed.
//
// Uses blocking POSIX calls directly. It runs once on the UI thread during
// startup, before the first profile exists, and looks at a few dozen entries.
bool HoldsNoProfileData(const base::FilePath& user_data_dir);

}  // namespace ahoi::os_crypt

#endif  // AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_DATA_DIR_H_
