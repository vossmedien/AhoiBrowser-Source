// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/os_crypt/safe_storage_messages.h"

#include <Security/SecBase.h>

#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::os_crypt {
namespace {

TEST(SafeStorageMessagesTest, ClassifiesKeychainStatus) {
  EXPECT_EQ(SafeStorageProblem::kMissing,
            ClassifySafeStorageStatus(errSecItemNotFound));
  for (OSStatus status :
       {errSecAuthFailed, errSecUserCanceled, errSecInteractionNotAllowed,
        errSecInteractionRequired, errSecNoAccessForItem}) {
    SCOPED_TRACE(status);
    EXPECT_EQ(SafeStorageProblem::kNotAllowed,
              ClassifySafeStorageStatus(status));
  }
  EXPECT_EQ(SafeStorageProblem::kDifferentKey,
            ClassifySafeStorageStatus(kSafeStorageKeyMismatchStatus));
  EXPECT_EQ(SafeStorageProblem::kOther,
            ClassifySafeStorageStatus(errSecDecode));
  EXPECT_EQ(SafeStorageProblem::kOther, ClassifySafeStorageStatus(errSecIO));
}

TEST(SafeStorageMessagesTest, GermanForGermanLocales) {
  for (const char* locale : {"de", "de-DE", "de_AT"}) {
    SCOPED_TRACE(locale);
    const SafeStorageMessage message =
        GetSafeStorageMessage(errSecItemNotFound, locale);
    EXPECT_EQ("Erneut versuchen", message.retry_button);
    EXPECT_EQ("Beenden", message.quit_button);
    EXPECT_NE(
        std::string::npos,
        message.body.find("Es wurde nichts überschrieben oder gelöscht."));
  }
}

TEST(SafeStorageMessagesTest, EnglishForEveryOtherLocale) {
  for (const char* locale : {"en-US", "en-GB", "fr", ""}) {
    SCOPED_TRACE(locale);
    const SafeStorageMessage message =
        GetSafeStorageMessage(errSecAuthFailed, locale);
    EXPECT_EQ("Try Again", message.retry_button);
    EXPECT_EQ("Quit", message.quit_button);
    EXPECT_NE(std::string::npos,
              message.body.find("Nothing was overwritten or deleted."));
  }
}

// Each problem has its own title and says that nothing was lost; the
// missing-key text never suggests that a new key is an option.
TEST(SafeStorageMessagesTest, EveryProblemNamesTheItemAndTheOutcome) {
  const SafeStorageMessage missing =
      GetSafeStorageMessage(errSecItemNotFound, "en-US");
  const SafeStorageMessage not_allowed =
      GetSafeStorageMessage(errSecAuthFailed, "en-US");
  const SafeStorageMessage different_key =
      GetSafeStorageMessage(kSafeStorageKeyMismatchStatus, "en-US");
  const SafeStorageMessage other = GetSafeStorageMessage(errSecIO, "en-US");
  EXPECT_NE(missing.title, not_allowed.title);
  EXPECT_NE(missing.title, different_key.title);
  EXPECT_NE(missing.title, other.title);
  EXPECT_NE(not_allowed.title, different_key.title);
  EXPECT_NE(not_allowed.title, other.title);
  EXPECT_NE(different_key.title, other.title);
  for (const SafeStorageMessage& message :
       {missing, not_allowed, different_key, other}) {
    EXPECT_NE(std::string::npos, message.title.find("Ahoi Safe Storage"));
    EXPECT_NE(std::string::npos,
              message.body.find("Nothing was overwritten or deleted."));
  }
  EXPECT_NE(std::string::npos, missing.body.find("did not create a new one"));
}

TEST(SafeStorageMessagesTest, OtherProblemQuotesTheStatus) {
  EXPECT_NE(std::string::npos, GetSafeStorageMessage(errSecIO, "en-US")
                                   .body.find("(keychain error -36)"));
  EXPECT_NE(std::string::npos, GetSafeStorageMessage(errSecDecode, "de")
                                   .body.find("(Schlüsselbund-Fehler -26275)"));
}

}  // namespace
}  // namespace ahoi::os_crypt
