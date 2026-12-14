// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_service.h"

#include <memory>
#include <string>

#include "ahoi/browser/control/control_prefs.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

bool StoreToken(const std::string&, const std::string&) {
  return true;
}

class ControlServiceTest : public testing::Test {
 protected:
  void SetUp() override {
    // The temp folder of a macOS user is too long for `sun_path`.
    ASSERT_TRUE(
        directory_.CreateUniqueTempDirUnderPath(base::FilePath("/tmp")));
    SetTokenStoreForTesting(&StoreToken);
    TestingProfile::Builder builder;
    builder.SetPath(directory_.GetPath().AppendASCII("p"));
    profile_ = builder.Build();
  }

  void TearDown() override {
    profile_.reset();
    environment_.RunUntilIdle();
    SetTokenStoreForTesting(nullptr);
  }

  content::BrowserTaskEnvironment environment_;
  base::ScopedTempDir directory_;
  std::unique_ptr<TestingProfile> profile_;
};

// #98: a window that tab restore creates builds the service from its sidebar,
// long after startup, on the UI thread where blocking is disallowed. Building
// it there must not touch the file system; the socket follows from a MayBlock
// sequence.
TEST_F(ControlServiceTest, BuildingTheServiceAfterStartupNeverBlocks) {
  SetControlEnabled(*profile_->GetPrefs(), true);

  ControlService* service = nullptr;
  {
    base::ScopedDisallowBlocking no_blocking;
    service = ControlServiceFactory::GetForProfile(profile_.get());
  }
  ASSERT_TRUE(service);
  EXPECT_FALSE(service->is_running());

  environment_.RunUntilIdle();
  EXPECT_TRUE(service->is_running());
  EXPECT_TRUE(base::PathExists(service->socket_path()));
}

TEST_F(ControlServiceTest, AServiceWithControlOffCreatesNoSocket) {
  SetControlEnabled(*profile_->GetPrefs(), false);

  ControlService* service = ControlServiceFactory::GetForProfile(profile_.get());
  ASSERT_TRUE(service);
  environment_.RunUntilIdle();
  EXPECT_FALSE(service->is_running());
  EXPECT_FALSE(base::PathExists(service->socket_path()));
}

}  // namespace
}  // namespace ahoi::control
