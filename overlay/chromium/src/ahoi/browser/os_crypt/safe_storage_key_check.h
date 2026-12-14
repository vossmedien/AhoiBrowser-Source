// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_KEY_CHECK_H_
#define AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_KEY_CHECK_H_

#include <string>
#include <string_view>

namespace base {
class FilePath;
}

namespace ahoi::os_crypt {

// The Keychain item is one per macOS user, a data directory is not: a second
// directory, or a start after the item was lost, can leave a different secret
// in the item than the one a directory's data was encrypted with. Handing
// that secret out makes Chromium delete the saved passwords and drop the
// cookies it cannot decrypt. Each data directory therefore records which
// secret it belongs to, and a secret that does not match is not used.
//
// The record also remembers that a directory has not been given a key yet.
// A first start that ends without a key still writes preferences; without
// that memory the next start would take them for data of a lost key.

// The file in the data directory that holds the record.
inline constexpr char kSafeStorageKeyCheckFilename[] =
    "Ahoi Safe Storage Check";

enum class SafeStorageKeyCheck {
  // The directory's record is the one of this secret.
  kMatches,
  // The record of this secret was written: the directory had no record, or
  // no key had been handed out for it yet.
  kRecorded,
  // The directory records another secret. Nothing was written.
  kDiffers,
  // The record exists but cannot be used (unreadable, malformed), or a first
  // record could not be written. Nothing is known; the secret is used as it
  // was before records existed.
  kUnverified,
  // No key has been handed out for this directory yet, and its record still
  // says so because the record of this secret could not be written. The
  // secret must not be used: the directory would keep its permission to get
  // a new item after data was encrypted with this one.
  kNotRecorded,
};

// The record of `secret`: "v1:" and the HMAC-SHA-256 of a fixed label under
// the secret, in lower-case hex. It identifies the secret without revealing
// it.
std::string SafeStorageKeyCheckValue(std::string_view secret);

// Records that no key has been handed out for `user_data_dir` yet. For a
// directory that holds no profile data, before the first Keychain read.
// Replaces an older record, which describes nothing in such a directory.
// POSIX calls only: it runs on the UI thread during start-up.
void MarkSafeStorageKeyPending(const base::FilePath& user_data_dir);

// True when the record says that no key has been handed out yet. POSIX calls
// only, as above.
bool IsSafeStorageKeyPending(const base::FilePath& user_data_dir);

// Compares `secret` with the record in `user_data_dir`, or writes its record
// when `no_key_yet` says that the directory has not been given a key so far.
// Blocks on file IO. Call on a thread that may block.
SafeStorageKeyCheck CheckSafeStorageKey(const base::FilePath& user_data_dir,
                                        std::string_view secret,
                                        bool no_key_yet);

}  // namespace ahoi::os_crypt

#endif  // AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_KEY_CHECK_H_
