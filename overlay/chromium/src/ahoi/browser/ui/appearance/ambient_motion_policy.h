// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_AMBIENT_MOTION_POLICY_H_
#define AHOI_BROWSER_UI_APPEARANCE_AMBIENT_MOTION_POLICY_H_

#include <memory>

#include "base/functional/callback.h"

namespace ahoi::appearance {

// Inputs for decorative, endlessly repeating motion such as the moving sail
// background of an empty window. Such motion carries no information, so every
// signal that the user cannot see it or does not want it stops it.
struct AmbientMotionSignals {
  // The surface is in a visible view hierarchy and has a non-empty size.
  bool drawn = false;
  // Its window is the active (key) window. Background windows and windows
  // covered by another application stay still.
  bool window_active = false;
  bool window_minimized = false;
  // No part of the window is visible on screen: covered by other windows, on
  // another Space or with the display asleep.
  bool window_occluded = false;
  // macOS "Reduce motion" or Chromium's rich-animation switch.
  bool reduced_motion = false;
  // macOS Low Power Mode.
  bool low_power_mode = false;
  // The user's choice "Aus" for the background motion (BackgroundMotion).
  bool motion_off = false;
};

bool AllowsAmbientMotion(const AmbientMotionSignals& signals);

// "Bewegung des Hintergrunds" under Darstellung (#120, user 22 Nov): how much
// the empty window's sail scene moves. "Reduce motion" and Low Power Mode
// take precedence over every level. Stored as an integer profile pref, not
// synced: the cost belongs to the device.
enum class BackgroundMotion : int {
  kOff = 0,
  kCalm = 1,
  kBalanced = 2,
  kFull = 3,
};
inline constexpr char kBackgroundMotionPref[] =
    "ahoi.appearance.background_motion";
inline constexpr BackgroundMotion kDefaultBackgroundMotion =
    BackgroundMotion::kBalanced;

// An unknown stored value reads as the default.
BackgroundMotion BackgroundMotionFromPref(int value);

// How a moving scene runs: the display rate requested for every animation,
// in frames per second, and whether the camera drifts over the drawing. The
// motion runs as repeating Core Animation animations in the render server;
// its cost is the render server compositing the window at that rate (see
// docs/design/2026-11-17-segel-hintergrund-lebendig.md).
struct MotionStyle {
  float frame_rate = 30.0f;
  bool camera_drift = true;
};

// The levels' styles. Full is the motion as designed for #94 (22 Nov).
// Balanced, the default, is meant to keep the motion's extra load within 5 %
// of one core including the render server; the lead's decision of 22 Nov
// picks it by measurement on the candidate: 20, then 15 frames per second,
// else no camera at 20. Until a measurement confirms it the settings page
// names only rate and camera, not the load (#120).
inline constexpr MotionStyle kFullMotion{.frame_rate = 30.0f,
                                         .camera_drift = true};
inline constexpr MotionStyle kBalancedMotion{.frame_rate = 20.0f,
                                             .camera_drift = true};
inline constexpr MotionStyle kCalmMotion{.frame_rate = 15.0f,
                                         .camera_drift = false};

// The style of a level that moves (kOff keeps the still image and has the
// calm style here). The measuring switches below replace rate and camera.
MotionStyle MotionStyleFor(BackgroundMotion motion);

// Forces IsLowPowerModeEnabled() to true, as --force-prefers-reduced-motion
// does for reduced motion: verifying the still image under Low Power Mode on
// a shared machine without changing its power settings.
inline constexpr char kForceLowPowerModeSwitch[] = "ahoi-force-low-power-mode";

// Measuring switches for the motion's cost (#94, 22 Nov): the frame rate
// (--ahoi-ambient-frame-rate=<1..120>) and a still camera
// (--ahoi-no-camera-drift). Like the switch above, they replace only a
// reading; without them the level's values apply.
inline constexpr char kAmbientFrameRateSwitch[] = "ahoi-ambient-frame-rate";
inline constexpr char kNoCameraDriftSwitch[] = "ahoi-no-camera-drift";

// Reads macOS Low Power Mode (or the switch above). Always false on other
// platforms without the switch.
bool IsLowPowerModeEnabled();

// Runs `changed` on the creating sequence whenever Low Power Mode toggles.
// Does nothing on platforms without such a mode.
class LowPowerModeObserver final {
 public:
  explicit LowPowerModeObserver(base::RepeatingClosure changed);
  LowPowerModeObserver(const LowPowerModeObserver&) = delete;
  LowPowerModeObserver& operator=(const LowPowerModeObserver&) = delete;
  ~LowPowerModeObserver();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_AMBIENT_MOTION_POLICY_H_
