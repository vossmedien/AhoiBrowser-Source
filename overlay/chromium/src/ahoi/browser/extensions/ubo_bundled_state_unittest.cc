// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/extensions/ubo_bundled_state.h"

#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::extensions {
namespace {

UboBundledInputs Ready() {
  UboBundledInputs inputs;
  inputs.classic_enabled = true;
  inputs.bundle_provisioned = true;
  return inputs;
}

TEST(UboBundledStateTest, DisabledOrUnprovisionedDoesNothing) {
  UboBundledInputs inputs = Ready();
  inputs.classic_enabled = false;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(inputs));
  inputs = Ready();
  inputs.bundle_provisioned = false;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, NewProfileInstallsWithoutNotice) {
  UboBundledInputs inputs = Ready();
  inputs.new_profile = true;
  EXPECT_EQ(UboBundledAction::kInstall, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, ExistingProfileInstallsOnceWithNotice) {
  UboBundledInputs inputs = Ready();
  EXPECT_EQ(UboBundledAction::kInstallWithNotice,
            DecideUboBundledAction(inputs));
  // Handled before (e.g. the install was interrupted): no second notice.
  inputs.handled_before = true;
  EXPECT_EQ(UboBundledAction::kInstall, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, UserRemovalAlwaysWins) {
  UboBundledInputs inputs = Ready();
  inputs.user_removed = true;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(inputs));
  inputs.new_profile = true;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(inputs));
  inputs.handled_before = true;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, InstalledAuthorizedClassicIsRecordedNotReinstalled) {
  UboBundledInputs inputs = Ready();
  inputs.classic_installed = true;
  inputs.classic_authorized = true;
  EXPECT_EQ(UboBundledAction::kRecordHandled, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, NeverInstallsASecondIdentity) {
  UboBundledInputs inputs = Ready();
  inputs.classic_installed = true;
  EXPECT_EQ(UboBundledAction::kConflict, DecideUboBundledAction(inputs));
  inputs = Ready();
  inputs.former_classic_installed = true;
  EXPECT_EQ(UboBundledAction::kConflict, DecideUboBundledAction(inputs));
}

TEST(UboBundledStateTest, ReauthorizesMv2DisabledHandledBundledCopy) {
  UboBundledInputs inputs = Ready();
  inputs.classic_installed = true;
  inputs.handled_before = true;
  inputs.handled_version_matches_current = true;
  inputs.classic_disabled_for_mv2 = true;
  EXPECT_EQ(UboBundledAction::kReauthorize, DecideUboBundledAction(inputs));

  // Missing any single guard keeps fail-closed conflict or user-removal.
  UboBundledInputs wrong_version = inputs;
  wrong_version.handled_version_matches_current = false;
  EXPECT_EQ(UboBundledAction::kConflict, DecideUboBundledAction(wrong_version));

  UboBundledInputs not_mv2_disabled = inputs;
  not_mv2_disabled.classic_disabled_for_mv2 = false;
  EXPECT_EQ(UboBundledAction::kConflict,
            DecideUboBundledAction(not_mv2_disabled));

  UboBundledInputs with_former = inputs;
  with_former.former_classic_installed = true;
  EXPECT_EQ(UboBundledAction::kConflict, DecideUboBundledAction(with_former));

  UboBundledInputs user_removed = inputs;
  user_removed.user_removed = true;
  EXPECT_EQ(UboBundledAction::kNone, DecideUboBundledAction(user_removed));
}

class UboBundledPrefsTest : public ::testing::Test {
 protected:
  void SetUp() override { RegisterUboBundledProfilePrefs(prefs_.registry()); }
  sync_preferences::TestingPrefServiceSyncable prefs_;
};

TEST_F(UboBundledPrefsTest, RemovalMarkPersistsAndClearsPendingNotice) {
  EXPECT_FALSE(ReadUboBundledHandledMatchesCurrent(prefs_));
  WriteUboBundledHandled(&prefs_, /*notice_pending=*/true);
  EXPECT_TRUE(ReadUboBundledHandled(prefs_));
  EXPECT_TRUE(ReadUboBundledHandledMatchesCurrent(prefs_));
  EXPECT_TRUE(ReadUboBundledNoticePending(prefs_));

  WriteUboBundledUserRemoved(&prefs_, true);
  EXPECT_TRUE(ReadUboBundledUserRemoved(prefs_));
  EXPECT_FALSE(ReadUboBundledNoticePending(prefs_));
  // Handled stays recorded, so a restore never shows the notice again.
  EXPECT_TRUE(ReadUboBundledHandled(prefs_));

  WriteUboBundledUserRemoved(&prefs_, false);
  EXPECT_FALSE(ReadUboBundledUserRemoved(prefs_));
}

TEST_F(UboBundledPrefsTest, AcknowledgeClearsOnlyTheNotice) {
  WriteUboBundledHandled(&prefs_, /*notice_pending=*/true);
  ClearUboBundledNoticePending(&prefs_);
  EXPECT_FALSE(ReadUboBundledNoticePending(prefs_));
  EXPECT_TRUE(ReadUboBundledHandled(prefs_));
  EXPECT_FALSE(ReadUboBundledUserRemoved(prefs_));
}

TEST_F(UboBundledPrefsTest, BundledPrefsStayOnThisDevice) {
  for (const char* name : {kUboBundledHandledVersionPref,
                           kUboBundledUserRemovedPref,
                           kUboBundledNoticePendingPref}) {
    ASSERT_TRUE(prefs_.FindPreference(name)) << name;
    EXPECT_EQ(0u, prefs_.registry()->GetRegistrationFlags(name)) << name;
  }
}

}  // namespace
}  // namespace ahoi::extensions
