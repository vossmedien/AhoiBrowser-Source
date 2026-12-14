// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/motion/motion_trace.h"

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/logging.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/task/thread_pool.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/time/time.h"
#include "cc/metrics/frame_sequence_metrics.h"
#include "ui/compositor/compositor.h"

namespace ahoi::motion {
namespace {

constexpr char kTraceSwitch[] = "ahoi-motion-trace";
constexpr char kHoldSwitch[] = "ahoi-motion-hold";

const base::FilePath& TracePath() {
  static const base::NoDestructor<base::FilePath> path([] {
    return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(kTraceSwitch);
  }());
  return *path;
}

const std::optional<double>& ConfiguredHold() {
  static const base::NoDestructor<std::optional<double>> hold([] {
    double value = 0.0;
    if (!base::StringToDouble(
            base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                kHoldSwitch),
            &value) ||
        !std::isfinite(value) || value < 0.0 || value > 1.0) {
      return std::optional<double>();
    }
    return std::optional<double>(value);
  }());
  return *hold;
}

base::SequencedTaskRunner& TraceWriter() {
  static const base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>>
      runner(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT}));
  return **runner;
}

void AppendTraceLine(base::FilePath path, std::string line) {
  base::File file(path, base::File::FLAG_OPEN_ALWAYS | base::File::FLAG_APPEND);
  if (!file.IsValid() || !file.WriteAtCurrentPosAndCheck(base::as_byte_span(line))) {
    LOG(ERROR) << "Could not append Ahoi motion diagnostics";
  }
}

void WriteLine(std::string line) {
  if (!IsTracing()) {
    return;
  }
  TraceWriter().PostTask(FROM_HERE,
                         base::BindOnce(&AppendTraceLine, TracePath(),
                                        std::move(line)));
}

void RecordTrackerReport(
    const char* transition,
    Token token,
    base::TimeTicks started,
    const cc::FrameSequenceMetrics::CustomReportData& data) {
  base::TimeDelta longest_gap;
  for (const auto& jank : data.janks) {
    longest_gap = std::max(longest_gap, jank.duration);
  }
  RecordThroughput(transition, token, started, base::TimeTicks::Now(),
                   data.frames_expected_v3,
                   data.frames_expected_v3 -
                       std::min(data.frames_expected_v3,
                                data.frames_dropped_v3),
                   longest_gap);
}

const char* TokenName(Token token) {
  switch (token) {
    case Token::kQuick:
      return "quick";
    case Token::kNormal:
      return "normal";
    case Token::kEmphasized:
      return "emphasized";
  }
  return "unknown";
}

}  // namespace

bool IsTracing() {
  return !TracePath().empty();
}

std::optional<double> HoldValue() {
  return ConfiguredHold();
}

double HoldProgress(double progress) {
  return ApplyHold(progress, ConfiguredHold());
}

double ApplyHold(double progress, std::optional<double> hold) {
  const double clamped = std::clamp(progress, 0.0, 1.0);
  if (!hold || clamped <= 0.0 || clamped >= 1.0) {
    return clamped;
  }
  return *hold;
}

void RecordFrame(const char* transition, Token token, double progress) {
  if (!IsTracing()) {
    return;
  }
  WriteLine(base::StringPrintf(
      "t_us=%" PRId64 " transition=%s token=%s progress=%.3f\n",
      base::TimeTicks::Now().since_origin().InMicroseconds(), transition,
      TokenName(token), std::clamp(progress, 0.0, 1.0)));
}

void RecordThroughput(const char* transition,
                      Token token,
                      base::TimeTicks start,
                      base::TimeTicks end,
                      uint32_t expected_frames,
                      uint32_t delivered_frames,
                      base::TimeDelta longest_gap) {
  if (!IsTracing()) {
    return;
  }
  WriteLine(base::StringPrintf(
      "transition=%s token=%s start_us=%" PRId64 " end_us=%" PRId64
      " expected_frames=%u delivered_frames=%u longest_gap_us=%" PRId64
      "\n",
      transition, TokenName(token), start.since_origin().InMicroseconds(),
      end.since_origin().InMicroseconds(), expected_frames, delivered_frames,
      longest_gap.InMicroseconds()));
}

CompositorTransitionTrace::CompositorTransitionTrace() = default;

CompositorTransitionTrace::~CompositorTransitionTrace() {
  Stop();
}

void CompositorTransitionTrace::Start(ui::Compositor* compositor,
                                      const char* transition,
                                      Token token) {
  Stop();
  if (!IsTracing() || !compositor) {
    return;
  }
  const base::TimeTicks started = base::TimeTicks::Now();
  tracker_.emplace(compositor->RequestNewCompositorMetricsTracker());
  tracker_->Start(base::BindOnce(&RecordTrackerReport, transition, token,
                                 started));
}

void CompositorTransitionTrace::Stop() {
  if (tracker_) {
    tracker_->Stop();
    tracker_.reset();
  }
}

}  // namespace ahoi::motion
