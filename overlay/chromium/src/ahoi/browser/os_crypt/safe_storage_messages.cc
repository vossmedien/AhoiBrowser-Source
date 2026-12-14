// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/os_crypt/safe_storage_messages.h"

#include <Security/SecBase.h>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"

namespace ahoi::os_crypt {
namespace {

struct Texts {
  std::string_view missing_title;
  std::string_view missing_body;
  std::string_view not_allowed_title;
  std::string_view not_allowed_body;
  std::string_view different_key_title;
  std::string_view different_key_body;
  std::string_view other_title;
  // Followed by the status code and `other_body_end`.
  std::string_view other_body_start;
  std::string_view other_body_end;
  std::string_view retry_button;
  std::string_view quit_button;
};

constexpr Texts kEnglish = {
    "Ahoi can’t find its key “Ahoi Safe Storage”",
    "The saved passwords and cookies in this data folder are encrypted with "
    "the key “Ahoi Safe Storage” from your login keychain. Ahoi did "
    "not find it and did not create a new one, because a new key cannot "
    "unlock the existing data. Nothing was overwritten or deleted.\n\nIf "
    "the keychain was only unavailable for a moment, try again. Otherwise "
    "quit Ahoi and restore the keychain item from a backup.",
    "Ahoi isn’t allowed to read its key “Ahoi Safe Storage”",
    "Ahoi protects saved passwords and cookies with the key “Ahoi Safe "
    "Storage” from your login keychain, and macOS did not let Ahoi read "
    "it. Nothing was overwritten or deleted.\n\nUnlock your login "
    "keychain, or choose “Always Allow” when macOS asks, then try again.",
    "The key “Ahoi Safe Storage” doesn’t fit this data folder",
    "The saved passwords and cookies in this data folder were encrypted "
    "with a different key than the “Ahoi Safe Storage” item that is in "
    "your login keychain now. Ahoi did not open them with it, because "
    "whatever that key cannot unlock would be discarded. Nothing was "
    "overwritten or deleted.\n\nRestore the original keychain item from a "
    "backup, then try again. Otherwise quit Ahoi.",
    "Ahoi couldn’t read its key “Ahoi Safe Storage”",
    "Ahoi protects saved passwords and cookies with the key “Ahoi Safe "
    "Storage” from your login keychain, and the keychain reported an "
    "error (keychain error ",
    "). Nothing was overwritten or deleted.\n\nTry again, or quit Ahoi "
    "and open it later.",
    "Try Again",
    "Quit",
};

constexpr Texts kGerman = {
    "Ahoi findet seinen Schlüssel „Ahoi Safe Storage“ nicht",
    "Die gespeicherten Passwörter und Cookies in diesem Datenordner sind "
    "mit dem Schlüssel „Ahoi Safe Storage“ aus deinem "
    "Anmelde-Schlüsselbund verschlüsselt. Ahoi hat ihn nicht "
    "gefunden und keinen neuen angelegt, weil ein neuer Schlüssel die "
    "vorhandenen Daten nicht entsperren kann. Es wurde nichts "
    "überschrieben oder gelöscht.\n\nWar der Schlüsselbund nur kurz nicht "
    "erreichbar, versuche es erneut. Andernfalls beende Ahoi und stelle "
    "den Schlüsselbund-Eintrag aus einem Backup wieder her.",
    "Ahoi darf seinen Schlüssel „Ahoi Safe Storage“ nicht "
    "lesen",
    "Ahoi schützt gespeicherte Passwörter und Cookies mit dem Schlüssel "
    "„Ahoi Safe Storage“ aus deinem Anmelde-Schlüsselbund, und macOS hat "
    "Ahoi den Zugriff nicht erlaubt. Es wurde nichts überschrieben oder "
    "gelöscht.\n\nEntsperre deinen Anmelde-Schlüsselbund oder wähle "
    "„Immer erlauben“, wenn macOS fragt, und versuche es dann erneut.",
    "Der Schlüssel „Ahoi Safe Storage“ passt nicht zu diesem Datenordner",
    "Die gespeicherten Passwörter und Cookies in diesem Datenordner wurden "
    "mit einem anderen Schlüssel verschlüsselt als dem Eintrag „Ahoi Safe "
    "Storage“, der jetzt in deinem Anmelde-Schlüsselbund liegt. Ahoi hat "
    "sie damit nicht geöffnet, weil sonst verworfen würde, was dieser "
    "Schlüssel nicht entsperren kann. Es wurde nichts überschrieben oder "
    "gelöscht.\n\nStelle den ursprünglichen Schlüsselbund-Eintrag aus "
    "einem Backup wieder her und versuche es dann erneut. Andernfalls "
    "beende Ahoi.",
    "Ahoi konnte seinen Schlüssel „Ahoi Safe Storage“ nicht "
    "lesen",
    "Ahoi schützt gespeicherte Passwörter und Cookies mit dem Schlüssel "
    "„Ahoi Safe Storage“ aus deinem Anmelde-Schlüsselbund, und der "
    "Schlüsselbund hat einen Fehler gemeldet (Schlüsselbund-Fehler ",
    "). Es wurde nichts überschrieben oder gelöscht.\n\nVersuche es "
    "erneut oder beende Ahoi und öffne es später wieder.",
    "Erneut versuchen",
    "Beenden",
};

const Texts& TextsForLocale(std::string_view locale) {
  if (locale == "de" || locale.starts_with("de-") ||
      locale.starts_with("de_")) {
    return kGerman;
  }
  return kEnglish;
}

}  // namespace

SafeStorageProblem ClassifySafeStorageStatus(int32_t keychain_status) {
  if (keychain_status == kSafeStorageKeyMismatchStatus) {
    return SafeStorageProblem::kDifferentKey;
  }
  switch (keychain_status) {
    case errSecItemNotFound:
      return SafeStorageProblem::kMissing;
    case errSecAuthFailed:
    case errSecUserCanceled:
    case errSecInteractionNotAllowed:
    case errSecInteractionRequired:
    case errSecNoAccessForItem:
      return SafeStorageProblem::kNotAllowed;
    default:
      return SafeStorageProblem::kOther;
  }
}

SafeStorageMessage GetSafeStorageMessage(int32_t keychain_status,
                                         std::string_view locale) {
  const Texts& texts = TextsForLocale(locale);
  SafeStorageMessage message;
  message.retry_button = std::string(texts.retry_button);
  message.quit_button = std::string(texts.quit_button);
  switch (ClassifySafeStorageStatus(keychain_status)) {
    case SafeStorageProblem::kMissing:
      message.title = std::string(texts.missing_title);
      message.body = std::string(texts.missing_body);
      break;
    case SafeStorageProblem::kNotAllowed:
      message.title = std::string(texts.not_allowed_title);
      message.body = std::string(texts.not_allowed_body);
      break;
    case SafeStorageProblem::kDifferentKey:
      message.title = std::string(texts.different_key_title);
      message.body = std::string(texts.different_key_body);
      break;
    case SafeStorageProblem::kOther:
      message.title = std::string(texts.other_title);
      message.body =
          base::StrCat({texts.other_body_start,
                        base::NumberToString(keychain_status),
                        texts.other_body_end});
      break;
  }
  return message;
}

}  // namespace ahoi::os_crypt
