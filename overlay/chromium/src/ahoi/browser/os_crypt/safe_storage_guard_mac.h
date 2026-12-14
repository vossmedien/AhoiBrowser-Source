// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_GUARD_MAC_H_
#define AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_GUARD_MAC_H_

namespace base {
class FilePath;
}

namespace ahoi::os_crypt {

// Ends the start with an unreadable Safe Storage key at once, without the
// message: the status is logged and the process exits with a failure code.
// For journeys and other starts that nobody can answer.
inline constexpr char kSafeStorageNoDialogSwitch[] =
    "ahoi-safe-storage-no-dialog";

// Keeps the Safe Storage secret of an existing data directory from being
// replaced or worked around (patch 0117):
//
// - A missing "Ahoi Safe Storage" item is written, with a new random secret,
//   only when `user_data_dir` held no profile data at this call.
// - A secret that was read is used only when it is the one `user_data_dir`
//   records; see safe_storage_key_check.h.
// - A secret that stays unreadable, or is the wrong one, ends in a message
//   that offers to try again or to quit. OSCrypt never completes without the
//   key, so no consumer drops, resets or re-signs data it could not decrypt.
//   Quitting ends the process at once instead of shutting down in order.
//
// Does nothing with `--use-mock-keychain`: no real item is read or written
// then, and test runs must not wait for an answer.
//
// Call once on the UI thread, before the first Keychain read and before this
// run creates a profile directory.
void InstallSafeStorageGuard(const base::FilePath& user_data_dir);

}  // namespace ahoi::os_crypt

#endif  // AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_GUARD_MAC_H_
