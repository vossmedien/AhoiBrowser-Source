// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import <Foundation/Foundation.h>

#include <memory>

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/run_loop.h"
#include "base/test/scoped_command_line.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::appearance {
namespace {

void PostPowerStateChange() {
  [NSNotificationCenter.defaultCenter
      postNotificationName:NSProcessInfoPowerStateDidChangeNotification
                    object:NSProcessInfo.processInfo];
}

// The real path: macOS posts NSProcessInfoPowerStateDidChangeNotification when
// Low Power Mode toggles, and the observer hands it to its own sequence.
TEST(AmbientMotionPowerMacTest, PowerStateNotificationReachesTheOwner) {
  base::test::TaskEnvironment task_environment;
  base::RunLoop run_loop;
  int changes = 0;
  LowPowerModeObserver observer(base::BindRepeating(
      [](int* changes, base::RepeatingClosure quit) {
        ++*changes;
        quit.Run();
      },
      &changes, run_loop.QuitClosure()));
  PostPowerStateChange();
  run_loop.Run();
  EXPECT_EQ(1, changes);
}

// Foundation may post the notification on any thread.
TEST(AmbientMotionPowerMacTest, NotificationFromAnotherThreadHopsBack) {
  base::test::TaskEnvironment task_environment;
  base::RunLoop run_loop;
  int changes = 0;
  LowPowerModeObserver observer(base::BindRepeating(
      [](int* changes, base::RepeatingClosure quit) {
        ++*changes;
        quit.Run();
      },
      &changes, run_loop.QuitClosure()));
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
    PostPowerStateChange();
  });
  run_loop.Run();
  EXPECT_EQ(1, changes);
}

// A notification after the observer is gone is dropped.
TEST(AmbientMotionPowerMacTest, NoCallbackAfterTheObserverIsGone) {
  base::test::TaskEnvironment task_environment;
  int changes = 0;
  auto observer = std::make_unique<LowPowerModeObserver>(
      base::BindRepeating([](int* changes) { ++*changes; }, &changes));
  PostPowerStateChange();
  observer.reset();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(0, changes);
}

// The switch only replaces the reading of the signal; the pause rule itself
// is AllowsAmbientMotion, unchanged.
TEST(AmbientMotionPowerMacTest, SwitchForcesTheReading) {
  base::test::ScopedCommandLine command_line;
  const bool system = NSProcessInfo.processInfo.lowPowerModeEnabled;
  EXPECT_EQ(system, IsLowPowerModeEnabled());
  command_line.GetProcessCommandLine()->AppendSwitch(kForceLowPowerModeSwitch);
  EXPECT_TRUE(IsLowPowerModeEnabled());
}

}  // namespace
}  // namespace ahoi::appearance
