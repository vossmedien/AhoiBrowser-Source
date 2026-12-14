// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"

#include <string>

#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "build/build_config.h"

namespace ahoi::appearance {

bool AllowsAmbientMotion(const AmbientMotionSignals& signals) {
  return signals.drawn && signals.window_active && !signals.window_minimized &&
         !signals.window_occluded && !signals.reduced_motion &&
         !signals.low_power_mode && !signals.motion_off;
}

BackgroundMotion BackgroundMotionFromPref(int value) {
  switch (value) {
    case static_cast<int>(BackgroundMotion::kOff):
    case static_cast<int>(BackgroundMotion::kCalm):
    case static_cast<int>(BackgroundMotion::kBalanced):
    case static_cast<int>(BackgroundMotion::kFull):
      return static_cast<BackgroundMotion>(value);
    default:
      return kDefaultBackgroundMotion;
  }
}

MotionStyle MotionStyleFor(BackgroundMotion motion) {
  MotionStyle style;
  switch (motion) {
    case BackgroundMotion::kFull:
      style = kFullMotion;
      break;
    case BackgroundMotion::kBalanced:
      style = kBalancedMotion;
      break;
    case BackgroundMotion::kOff:
    case BackgroundMotion::kCalm:
      style = kCalmMotion;
      break;
  }
  const base::CommandLine& line = *base::CommandLine::ForCurrentProcess();
  int rate = 0;
  if (base::StringToInt(line.GetSwitchValueASCII(kAmbientFrameRateSwitch),
                        &rate) &&
      rate >= 1 && rate <= 120) {
    style.frame_rate = static_cast<float>(rate);
  }
  if (line.HasSwitch(kNoCameraDriftSwitch)) {
    style.camera_drift = false;
  }
  return style;
}

#if !BUILDFLAG(IS_MAC)
struct LowPowerModeObserver::Impl {};

bool IsLowPowerModeEnabled() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(
      kForceLowPowerModeSwitch);
}

LowPowerModeObserver::LowPowerModeObserver(base::RepeatingClosure changed) {}

LowPowerModeObserver::~LowPowerModeObserver() = default;
#endif

}  // namespace ahoi::appearance
