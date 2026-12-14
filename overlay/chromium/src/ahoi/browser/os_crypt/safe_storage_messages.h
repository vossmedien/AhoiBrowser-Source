// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_MESSAGES_H_
#define AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_MESSAGES_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace ahoi::os_crypt {

// Why the Safe Storage secret could not be read, as far as the user can act
// on it.
enum class SafeStorageProblem {
  // The item was not found and the data directory already holds profile data.
  kMissing,
  // macOS refused the read: denied or cancelled prompt, locked keychain, no
  // interaction possible.
  kNotAllowed,
  // The item was read, but the data directory records another key.
  kDifferentKey,
  // Anything else, including an item whose secret is empty or undecodable.
  kOther,
};

// The start-up message for an unreadable Safe Storage secret.
struct SafeStorageMessage {
  std::string title;
  std::string body;
  std::string retry_button;
  std::string quit_button;
};

// What the key provider reports instead of a Keychain status when the secret
// it read is not the one of the data directory. Equals
// os_crypt_async::KeychainKeyProvider::kAhoiKeyMismatch; the Keychain never
// answers 1.
inline constexpr int32_t kSafeStorageKeyMismatchStatus = 1;

// `keychain_status` is an OSStatus of Security.framework or
// kSafeStorageKeyMismatchStatus.
SafeStorageProblem ClassifySafeStorageStatus(int32_t keychain_status);

// German for a German `locale`, English otherwise. A `kOther` body names
// `keychain_status`, so a report can quote it.
SafeStorageMessage GetSafeStorageMessage(int32_t keychain_status,
                                         std::string_view locale);

}  // namespace ahoi::os_crypt

#endif  // AHOI_BROWSER_OS_CRYPT_SAFE_STORAGE_MESSAGES_H_
