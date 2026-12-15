// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fail-closed start follows Helium's
// prevent-reset-on-keychain-unavailability.patch (The Helium Authors,
// GPL-3.0) and ArdiaCore's ac_safe_storage.mm (Copyright 2026 Mantra Patel,
// Apache-2.0); see docs/THIRD_PARTY_REVIEW.md.
//
// Herkunft der übernommenen Teile:
//   1. Helium for macOS, https://github.com/imputnet/helium-macos
//      Commit:    37efe2c65dccc21aaf1d8ea66fd35d1348c386a8
//      Pfad:      patches/helium/macos/prevent-reset-on-keychain-unavailability.patch
//      Lizenz:    SPDX-License-Identifier: GPL-3.0
//      Copyright: The Helium Authors
//   2. ARDIA, https://github.com/mantrakp04/ardia
//      Commit:    c3878ecda687f64ca08dcd02049f2793c62fe09b
//      Pfad:      engine/ardiacore/src/ardia/core/ac_safe_storage.mm
//      Lizenz:    SPDX-License-Identifier: Apache-2.0
//      Copyright: Copyright 2026 Mantra Patel
// Siehe NOTICE im Repository-Root und docs/THIRD_PARTY_REVIEW.md.

#include "ahoi/browser/os_crypt/safe_storage_guard_mac.h"

#import <AppKit/AppKit.h>
#include <Security/SecBase.h>
#include <stdlib.h>

#include <atomic>
#include <string_view>
#include <utility>

#include "ahoi/browser/os_crypt/safe_storage_data_dir.h"
#include "ahoi/browser/os_crypt/safe_storage_key_check.h"
#include "ahoi/browser/os_crypt/safe_storage_messages.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/notreached.h"
#include "base/process/process.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "components/os_crypt/async/browser/keychain_key_provider.h"
#include "components/os_crypt/common/keychain_password_mac.h"
#include "components/os_crypt/common/os_crypt_switches.h"

namespace ahoi::os_crypt {
namespace {

static_assert(kSafeStorageKeyMismatchStatus ==
              os_crypt_async::KeychainKeyProvider::kAhoiKeyMismatch);

// True while no key has been handed out for the data directory: it held no
// profile data at installation, or an earlier start left it in that state.
// Decided once at installation and kept: profile directories that this run
// creates later hold nothing encrypted before the key exists. Read on the
// Keychain worker thread.
std::atomic<bool> g_no_key_yet{false};

bool IsNewItemAllowed() {
  return g_no_key_yet.load();
}

// Set once at installation, before the first Keychain read is posted, and
// only read afterwards, on the Keychain worker thread.
base::FilePath& UserDataDir() {
  static base::NoDestructor<base::FilePath> user_data_dir;
  return *user_data_dir;
}

// noErr when `secret` may be used for the data directory.
OSStatus CheckKeyOfDataDir(std::string_view secret) {
  switch (CheckSafeStorageKey(UserDataDir(), secret, g_no_key_yet.load())) {
    case SafeStorageKeyCheck::kMatches:
    case SafeStorageKeyCheck::kRecorded:
    case SafeStorageKeyCheck::kUnverified:
      return noErr;
    case SafeStorageKeyCheck::kDiffers:
      return kSafeStorageKeyMismatchStatus;
    case SafeStorageKeyCheck::kNotRecorded:
      // The data directory cannot be written. Reported like a failed read.
      return errSecIO;
  }
  NOTREACHED();
}

void AskAboutUnreadableKey(OSStatus status, base::OnceClosure retry) {
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          kSafeStorageNoDialogSwitch)) {
    LOG(ERROR) << "Ahoi Safe Storage key unreadable (" << status
               << "): quitting without message, as requested";
    base::Process::TerminateCurrentProcessImmediately(EXIT_FAILURE);
  }
  const SafeStorageMessage message = GetSafeStorageMessage(
      status, base::i18n::GetDefaultIcuLocale().tag_string());
  NSAlert* alert = [[NSAlert alloc] init];
  alert.alertStyle = NSAlertStyleCritical;
  alert.messageText = base::SysUTF8ToNSString(message.title);
  alert.informativeText = base::SysUTF8ToNSString(message.body);
  [alert addButtonWithTitle:base::SysUTF8ToNSString(message.retry_button)];
  [alert addButtonWithTitle:base::SysUTF8ToNSString(message.quit_button)];
  [NSApp activateIgnoringOtherApps:YES];
  if ([alert runModal] == NSAlertFirstButtonReturn) {
    LOG(WARNING) << "Ahoi Safe Storage key unreadable (" << status
                 << "): trying again";
    std::move(retry).Run();
    return;
  }
  LOG(ERROR) << "Ahoi Safe Storage key unreadable (" << status
             << "): quitting";
  // Not an orderly shutdown: that would write more preferences and session
  // state of a start that never had its key.
  base::Process::TerminateCurrentProcessImmediately(EXIT_FAILURE);
}

void OnSafeStorageUnreadable(OSStatus status, base::OnceClosure retry) {
  // Posted, because the alert runs a nested loop and the key provider is
  // still on the stack here.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&AskAboutUnreadableKey, status, std::move(retry)));
}

}  // namespace

void InstallSafeStorageGuard(const base::FilePath& user_data_dir) {
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          ::os_crypt::switches::kUseMockKeychain)) {
    return;
  }
  UserDataDir() = user_data_dir;
  if (HoldsNoProfileData(user_data_dir)) {
    // Remembered on disk: a start that ends without a key still writes
    // preferences, and the next start must not take them for data of a lost
    // key.
    MarkSafeStorageKeyPending(user_data_dir);
    g_no_key_yet = true;
  } else {
    g_no_key_yet =
        !user_data_dir.empty() && IsSafeStorageKeyPending(user_data_dir);
  }
  KeychainPassword::SetAhoiNewItemGate(&IsNewItemAllowed);
  os_crypt_async::KeychainKeyProvider::SetAhoiUnreadableHandler(
      &OnSafeStorageUnreadable);
  // Without a known directory there is nothing to compare with.
  if (!user_data_dir.empty()) {
    os_crypt_async::KeychainKeyProvider::SetAhoiKeyCheck(&CheckKeyOfDataDir);
  }
}

}  // namespace ahoi::os_crypt
