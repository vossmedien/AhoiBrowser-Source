// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MOTION_MOTION_TRACE_H_
#define AHOI_BROWSER_UI_MOTION_MOTION_TRACE_H_

#include <cstdint>
#include <optional>

#include "base/time/time.h"
#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ui/compositor/compositor_metrics_tracker.h"

namespace ui {
class Compositor;
}  // namespace ui

namespace ahoi::motion {

// Opt-in diagnostics for fixed UI transition names. It never records page
// content, profile names, input, URLs, or other user data.
bool IsTracing();
std::optional<double> HoldValue();
double ApplyHold(double progress, std::optional<double> hold);
double HoldProgress(double progress);
void RecordFrame(const char* transition, Token token, double progress);
void RecordThroughput(const char* transition,
                      Token token,
                      base::TimeTicks start,
                      base::TimeTicks end,
                      uint32_t expected_frames,
                      uint32_t delivered_frames,
                      base::TimeDelta longest_gap);

// Wraps Chromium 160's compositor throughput tracker. It records only when
// the opt-in trace switch is present and never derives frames from UI ticks.
class CompositorTransitionTrace {
 public:
  CompositorTransitionTrace();
  CompositorTransitionTrace(const CompositorTransitionTrace&) = delete;
  CompositorTransitionTrace& operator=(const CompositorTransitionTrace&) =
      delete;
  ~CompositorTransitionTrace();

  void Start(ui::Compositor* compositor,
             const char* transition,
             Token token);
  void Stop();

 private:
  std::optional<ui::ThroughputTracker> tracker_;
};

}  // namespace ahoi::motion

#endif  // AHOI_BROWSER_UI_MOTION_MOTION_TRACE_H_
