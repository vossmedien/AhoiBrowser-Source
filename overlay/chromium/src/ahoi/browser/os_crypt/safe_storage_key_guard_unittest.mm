// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Covers what patch 0117 changes in components/os_crypt: the gate for writing
// a missing Safe Storage item, the add-only write, and the key provider that
// keeps OSCrypt pending while the secret is unreadable or the wrong one. The
// scripted keychain follows the tests of ARDIA's
// chromium-safe-storage-no-silent-reset.patch (Copyright 2026 Mantra Patel,
// Apache-2.0); see docs/THIRD_PARTY_REVIEW.md.
//
// Herkunft der übernommenen Teile (Testaufbau, keine Testcodezeilen):
//   Projekt:   ARDIA, https://github.com/mantrakp04/ardia
//   Commit:    c3878ecda687f64ca08dcd02049f2793c62fe09b
//   Pfad:      engine/patches/chromium-safe-storage-no-silent-reset.patch
//   Lizenz:    SPDX-License-Identifier: Apache-2.0
//   Copyright: Copyright 2026 Mantra Patel
// Siehe NOTICE im Repository-Root und docs/THIRD_PARTY_REVIEW.md.

#include <Security/Security.h>

#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/functional/callback.h"
#include "base/memory/ptr_util.h"
#include "base/strings/string_view_util.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "components/os_crypt/async/browser/key_provider.h"
#include "components/os_crypt/async/browser/keychain_key_provider.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/os_crypt/common/keychain_password_mac.h"
#include "crypto/apple/fake_keychain_v2.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace os_crypt_async {

namespace {

constexpr char kLegacyService[] = "Chromium Safe Storage";
constexpr char kOwnSecret[] = "b3duLXNlY3JldC0xMjM0NTY3";
constexpr char kLegacySecret[] = "bGVnYWN5LXNlY3JldC0xMjM0";

using FindResult = base::expected<std::string, OSStatus>;

// Answers lookups of Ahoi's item from a queue; the last answer repeats. The
// legacy item has one fixed answer. Counts every lookup and write, and fails
// the test on the two calls that could overwrite an item.
class ScriptedKeychain : public crypto::apple::FakeKeychainV2 {
 public:
  ScriptedKeychain() : FakeKeychainV2("test-access-group") {}

  void QueueOwnFind(FindResult result) { own_finds_.push_back(result); }
  void set_legacy(FindResult result) { legacy_ = std::move(result); }
  void set_add_result(OSStatus result) { add_result_ = result; }

  int own_find_count() const { return own_find_count_; }
  int legacy_find_count() const { return legacy_find_count_; }
  int add_count() const { return add_count_; }
  const std::string& added_service() const { return added_service_; }
  const std::string& added_secret() const { return added_secret_; }

  // crypto::apple::KeychainV2:
  base::expected<std::vector<uint8_t>, OSStatus> FindGenericPassword(
      std::string_view service_name,
      std::string_view account_name) override {
    FindResult result = legacy_;
    if (service_name == kLegacyService) {
      ++legacy_find_count_;
    } else {
      ++own_find_count_;
      result = own_finds_.front();
      if (own_finds_.size() > 1) {
        own_finds_.pop_front();
      }
    }
    if (!result.has_value()) {
      return base::unexpected(result.error());
    }
    return base::ToVector(base::as_byte_span(*result));
  }

  OSStatus AddGenericPasswordIfAbsent(
      std::string_view service_name,
      std::string_view account_name,
      base::span<const uint8_t> password) override {
    ++add_count_;
    if (add_result_ == noErr) {
      added_service_ = std::string(service_name);
      added_secret_ = std::string(base::as_string_view(password));
    }
    return add_result_;
  }

  OSStatus AddGenericPassword(std::string_view service_name,
                              std::string_view account_name,
                              base::span<const uint8_t> password) override {
    ADD_FAILURE() << "The Safe Storage item must only be added, never updated";
    return errSecWrPerm;
  }

  OSStatus ItemUpdate(CFDictionaryRef query,
                      CFDictionaryRef keychain_data) override {
    ADD_FAILURE() << "Keychain items must not be updated";
    return errSecWrPerm;
  }

 private:
  std::deque<FindResult> own_finds_;
  FindResult legacy_ = base::unexpected(errSecItemNotFound);
  OSStatus add_result_ = noErr;
  int own_find_count_ = 0;
  int legacy_find_count_ = 0;
  int add_count_ = 0;
  std::string added_service_;
  std::string added_secret_;
};

bool g_new_item_allowed = false;
bool g_key_is_of_data_dir = true;
std::string* g_checked_secret = nullptr;
int g_unreadable_calls = 0;
OSStatus g_unreadable_status = noErr;
base::OnceClosure* g_retry = nullptr;

bool IsNewItemAllowed() {
  return g_new_item_allowed;
}

OSStatus CheckKeyOfDataDir(std::string_view secret) {
  *g_checked_secret = std::string(secret);
  return g_key_is_of_data_dir ? noErr : KeychainKeyProvider::kAhoiKeyMismatch;
}

void OnUnreadable(OSStatus status, base::OnceClosure retry) {
  ++g_unreadable_calls;
  g_unreadable_status = status;
  *g_retry = std::move(retry);
}

using KeyResult = base::expected<Encryptor::Key, KeyProvider::KeyError>;
using KeyFuture = base::test::TestFuture<const std::string&, KeyResult>;

}  // namespace

// The fixture name is a friend of KeychainKeyProvider.
class AhoiKeychainKeyProviderTest : public testing::Test {
 protected:
  void SetUp() override {
    g_new_item_allowed = false;
    g_key_is_of_data_dir = true;
    g_checked_secret = &checked_secret_;
    g_unreadable_calls = 0;
    g_unreadable_status = noErr;
    g_retry = &retry_;
    KeychainPassword::SetAhoiNewItemGate(&IsNewItemAllowed);
    KeychainKeyProvider::SetAhoiUnreadableHandler(&OnUnreadable);
    KeychainKeyProvider::SetAhoiKeyCheck(&CheckKeyOfDataDir);
  }

  void TearDown() override {
    KeychainPassword::SetAhoiNewItemGate(nullptr);
    KeychainKeyProvider::SetAhoiUnreadableHandler(nullptr);
    KeychainKeyProvider::SetAhoiKeyCheck(nullptr);
    g_checked_secret = nullptr;
    g_retry = nullptr;
  }

  std::unique_ptr<KeychainKeyProvider> MakeProvider(
      crypto::apple::KeychainV2* keychain) {
    return base::WrapUnique(new KeychainKeyProvider(keychain));
  }

  void GetKey(KeychainKeyProvider& provider,
              KeyProvider::KeyCallback callback) {
    provider.GetKey(std::move(callback));
  }

  // Four reads, a second apart, and the hand-over to the handler.
  void RunAllAutomaticReads() {
    task_environment_.FastForwardBy(base::Seconds(10));
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::OnceClosure retry_;
  std::string checked_secret_;
};

// --- KeychainPassword: who may write a missing item -------------------------

TEST_F(AhoiKeychainKeyProviderTest, ExistingDataNeverGetsANewItem) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_FALSE(password.has_value());
  EXPECT_EQ(errSecItemNotFound, password.error());
  EXPECT_EQ(0, keychain.add_count());
  EXPECT_TRUE(KeychainPassword(keychain).GetPassword().empty());
  EXPECT_EQ(0, keychain.add_count());
}

// The legacy secret is no substitute either: the data of an existing
// directory was encrypted with the item that is missing.
TEST_F(AhoiKeychainKeyProviderTest, ExistingDataNeverAdoptsTheLegacySecret) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.set_legacy(kLegacySecret);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_FALSE(password.has_value());
  EXPECT_EQ(errSecItemNotFound, password.error());
  EXPECT_EQ(0, keychain.add_count());
}

TEST_F(AhoiKeychainKeyProviderTest, FreshDirectoryCreatesOneItem) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_EQ(24u, password->size());
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_EQ(KeychainPassword::GetServiceName(), keychain.added_service());
  EXPECT_EQ(*password, keychain.added_secret());
}

// A directory without profile data needs no old secret. It gets its own, and
// the legacy item is not even looked up, so macOS never asks for access to it.
TEST_F(AhoiKeychainKeyProviderTest, FreshDirectoryIgnoresTheLegacySecret) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.set_legacy(kLegacySecret);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_NE(kLegacySecret, *password);
  EXPECT_EQ(24u, password->size());
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_EQ(*password, keychain.added_secret());
  EXPECT_EQ(0, keychain.legacy_find_count());
}

// A legacy item that macOS refuses to hand out is no obstacle either.
TEST_F(AhoiKeychainKeyProviderTest, FreshDirectoryIgnoresADeniedLegacyItem) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.set_legacy(base::unexpected(errSecAuthFailed));

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_EQ(0, keychain.legacy_find_count());
}

// A new item that cannot be written is an error, not a key.
TEST_F(AhoiKeychainKeyProviderTest, FailedCreateKeepsItsStatus) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.set_add_result(errSecWrPerm);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_FALSE(password.has_value());
  EXPECT_EQ(errSecWrPerm, password.error());
}

// The item was only invisible to the first lookup. The add finds it in place
// and the existing secret wins over the new random one.
TEST_F(AhoiKeychainKeyProviderTest, ItemThatReappearsDuringCreateIsKept) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.QueueOwnFind(kOwnSecret);
  keychain.set_add_result(errSecDuplicateItem);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_EQ(kOwnSecret, *password);
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_TRUE(keychain.added_secret().empty());
}

// Without a gate, patch 0079's adoption still runs, and it never overwrites
// either.
TEST_F(AhoiKeychainKeyProviderTest, AdoptionWithoutGateKeepsAReappearedItem) {
  KeychainPassword::SetAhoiNewItemGate(nullptr);
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.QueueOwnFind(kOwnSecret);
  keychain.set_legacy(kLegacySecret);
  keychain.set_add_result(errSecDuplicateItem);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_EQ(kOwnSecret, *password);
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_EQ(1, keychain.legacy_find_count());
}

TEST_F(AhoiKeychainKeyProviderTest, AdoptionWithoutGateCopiesTheLegacySecret) {
  KeychainPassword::SetAhoiNewItemGate(nullptr);
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.set_legacy(kLegacySecret);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_TRUE(password.has_value());
  EXPECT_EQ(kLegacySecret, *password);
  EXPECT_EQ(1, keychain.add_count());
  EXPECT_EQ(kLegacySecret, keychain.added_secret());
}

TEST_F(AhoiKeychainKeyProviderTest, DeniedReadKeepsItsStatus) {
  g_new_item_allowed = true;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecAuthFailed));
  keychain.set_legacy(kLegacySecret);

  auto password = KeychainPassword(keychain).GetPasswordOrStatus();

  ASSERT_FALSE(password.has_value());
  EXPECT_EQ(errSecAuthFailed, password.error());
  EXPECT_EQ(0, keychain.add_count());
}

// --- KeychainKeyProvider: what happens while the secret is unreadable -------

TEST_F(AhoiKeychainKeyProviderTest, BrieflyInvisibleItemIsReadOnRetry) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  keychain.QueueOwnFind(kOwnSecret);
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  auto [tag, key] = future.Take();

  EXPECT_EQ("v10", tag);
  EXPECT_TRUE(key.has_value());
  EXPECT_EQ(3, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());
  EXPECT_EQ(0, g_unreadable_calls);
}

TEST_F(AhoiKeychainKeyProviderTest, MissingItemKeepsOSCryptPending) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  RunAllAutomaticReads();

  EXPECT_FALSE(future.IsReady());
  EXPECT_EQ(1, g_unreadable_calls);
  EXPECT_EQ(errSecItemNotFound, g_unreadable_status);
  EXPECT_EQ(4, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());
  ASSERT_TRUE(retry_);

  // "Try again" with the item still missing: another round, no key, no write.
  std::move(retry_).Run();
  RunAllAutomaticReads();

  EXPECT_FALSE(future.IsReady());
  EXPECT_EQ(2, g_unreadable_calls);
  EXPECT_EQ(8, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());
}

TEST_F(AhoiKeychainKeyProviderTest, TryAgainDeliversTheKeyOnceItIsBack) {
  ScriptedKeychain keychain;
  for (int i = 0; i < 4; ++i) {
    keychain.QueueOwnFind(base::unexpected(errSecItemNotFound));
  }
  keychain.QueueOwnFind(kOwnSecret);
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  RunAllAutomaticReads();
  ASSERT_FALSE(future.IsReady());
  ASSERT_TRUE(retry_);

  std::move(retry_).Run();
  auto [tag, key] = future.Take();

  EXPECT_TRUE(key.has_value());
  EXPECT_EQ(5, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());
  EXPECT_EQ(1, g_unreadable_calls);
}

// A refused prompt is not read again automatically; that would show the
// prompt four times.
TEST_F(AhoiKeychainKeyProviderTest, DeniedAccessAsksWithoutAutomaticRetry) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecAuthFailed));
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  RunAllAutomaticReads();

  EXPECT_FALSE(future.IsReady());
  EXPECT_EQ(1, g_unreadable_calls);
  EXPECT_EQ(errSecAuthFailed, g_unreadable_status);
  EXPECT_EQ(1, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());
}

TEST_F(AhoiKeychainKeyProviderTest, EmptySecretIsUnreadable) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(std::string());
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  RunAllAutomaticReads();

  EXPECT_FALSE(future.IsReady());
  EXPECT_EQ(1, g_unreadable_calls);
  EXPECT_EQ(errSecDecode, g_unreadable_status);
  EXPECT_EQ(0, keychain.add_count());
}

// The secret in the item is not the one of the data directory. Deriving a key
// from it would make consumers delete what it cannot decrypt.
TEST_F(AhoiKeychainKeyProviderTest, WrongKeyForTheDirectoryIsNotDelivered) {
  g_key_is_of_data_dir = false;
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(kOwnSecret);
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  RunAllAutomaticReads();

  EXPECT_FALSE(future.IsReady());
  EXPECT_EQ(kOwnSecret, checked_secret_);
  EXPECT_EQ(1, g_unreadable_calls);
  EXPECT_EQ(KeychainKeyProvider::kAhoiKeyMismatch, g_unreadable_status);
  EXPECT_EQ(1, keychain.own_find_count());
  EXPECT_EQ(0, keychain.add_count());

  // The original item is back: "Try again" delivers its key.
  g_key_is_of_data_dir = true;
  ASSERT_TRUE(retry_);
  std::move(retry_).Run();
  auto [tag, key] = future.Take();
  EXPECT_TRUE(key.has_value());
}

// The check sees the secret that was read, and a matching one is delivered.
TEST_F(AhoiKeychainKeyProviderTest, MatchingKeyIsCheckedAndDelivered) {
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(kOwnSecret);
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  auto [tag, key] = future.Take();

  EXPECT_TRUE(key.has_value());
  EXPECT_EQ(kOwnSecret, checked_secret_);
  EXPECT_EQ(0, g_unreadable_calls);
}

// Without the guard the provider behaves as upstream does.
TEST_F(AhoiKeychainKeyProviderTest, WithoutHandlerFailureIsReportedAtOnce) {
  KeychainKeyProvider::SetAhoiUnreadableHandler(nullptr);
  ScriptedKeychain keychain;
  keychain.QueueOwnFind(base::unexpected(errSecAuthFailed));
  std::unique_ptr<KeychainKeyProvider> provider = MakeProvider(&keychain);

  KeyFuture future;
  GetKey(*provider, future.GetCallback());
  auto [tag, key] = future.Take();

  ASSERT_FALSE(key.has_value());
  EXPECT_EQ(KeyProvider::KeyError::kTemporarilyUnavailable, key.error());
  EXPECT_EQ(1, keychain.own_find_count());
  EXPECT_EQ(0, g_unreadable_calls);
}

}  // namespace os_crypt_async
