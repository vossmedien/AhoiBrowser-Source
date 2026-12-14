// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/window_snapshot.h"

#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/handlers/read_actions.h"
#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/viz/common/frame_sinks/copy_output_request.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/base_window.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/views/widget/widget.h"

namespace ahoi::control {
namespace {

// Base64 turns three bytes into four characters, so a PNG of this size plus the
// response envelope still fits into one protocol message (kMaxMessageBytes).
constexpr size_t kMaxSnapshotBytes = 3'000'000;
static_assert(kMaxSnapshotBytes / 3 * 4 + 64 * 1024 < kMaxMessageBytes);

// One call's budget, the same as `page.screenshot`: a compositor that draws no
// frame must not keep the call open for ever.
constexpr base::TimeDelta kSnapshotBudget = base::Seconds(15);

// A copy request can come back empty when the frame it belonged to was dropped
// (a resize in flight, a lost frame sink). The next frame usually has it.
constexpr int kMaxAttempts = 3;

ControlResult MakeError(ErrorCode code, std::string message) {
  return ControlResult::Error(ErrorCodeToString(code), std::move(message));
}

// One `window.snapshot` call from the copy request to the answer. Lives on the
// UI sequence; the pending copy request, the PNG task and the budget timer each
// hold a reference, and `Finish` runs the completion exactly once.
class SnapshotJob : public base::RefCounted<SnapshotJob> {
 public:
  SnapshotJob(base::WeakPtr<views::Widget> widget,
              std::string window_id,
              WindowSnapshotCallback done)
      : widget_(std::move(widget)),
        window_id_(std::move(window_id)),
        done_(std::move(done)) {}

  void Start() {
    budget_.Start(FROM_HERE, kSnapshotBudget,
                  base::BindOnce(&SnapshotJob::OnBudgetExpired, this));
    RequestCopy();
  }

 private:
  friend class base::RefCounted<SnapshotJob>;
  ~SnapshotJob() = default;

  void RequestCopy() {
    views::Widget* widget = widget_.get();
    ui::Layer* layer = widget ? widget->GetLayer() : nullptr;
    if (!layer || !layer->GetCompositor()) {
      Finish(MakeError(ErrorCode::kNotFound,
                       "the window closed before its picture was taken"));
      return;
    }
    auto request = std::make_unique<viz::CopyOutputRequest>(
        viz::CopyOutputRequest::ResultFormat::RGBA,
        viz::CopyOutputRequest::ResultDestination::kSystemMemory,
        base::BindOnce(&SnapshotJob::OnCopied, this));
    request->set_result_task_runner(
        base::SequencedTaskRunner::GetCurrentDefault());
    // The compositor draws in device pixels. On a display with a whole-number
    // scale factor the copy is scaled back to logical points, which keeps the
    // picture in the coordinates of `window.list` and a quarter of the size.
    const float scale = layer->device_scale_factor();
    if (scale > 1.0f && scale == std::floor(scale)) {
      request->SetUniformScaleRatio(static_cast<int>(scale), 1);
    }
    layer->RequestCopyOfOutput(std::move(request));
  }

  void OnCopied(std::unique_ptr<viz::CopyOutputResult> result) {
    if (!done_) {
      return;
    }
    if (!result || result->IsEmpty()) {
      if (++attempts_ < kMaxAttempts) {
        RequestCopy();
        return;
      }
      Finish(MakeError(ErrorCode::kJobFailed,
                       "the window compositor returned no frame"));
      return;
    }
    SkBitmap bitmap = result->ScopedAccessSkBitmap().GetOutScopedBitmap();
    bitmap.setImmutable();
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&BuildWindowSnapshotResult, window_id_,
                       std::move(bitmap)),
        base::BindOnce(&SnapshotJob::Finish, this));
  }

  void OnBudgetExpired() {
    Finish(MakeError(
        ErrorCode::kJobFailed,
        "the window drew no frame within 15 s; its compositor may be paused"));
  }

  void Finish(ControlResult result) {
    if (!done_) {
      return;
    }
    // Stopping the timer drops its reference to this job.
    scoped_refptr<SnapshotJob> keep_alive(this);
    budget_.Stop();
    std::move(done_).Run(std::move(result));
  }

  base::WeakPtr<views::Widget> widget_;
  const std::string window_id_;
  WindowSnapshotCallback done_;
  base::OneShotTimer budget_;
  int attempts_ = 0;
};

}  // namespace

void WindowSnapshot(BrowserWindowInterface* browser,
                    const ControlParams& params,
                    WindowSnapshotCallback done) {
  if (std::optional<ControlResult> error =
          ValidateWindowSnapshotParams(params)) {
    std::move(done).Run(std::move(*error));
    return;
  }
  if (!browser) {
    std::move(done).Run(MakeError(
        ErrorCode::kNotFound, "windowId does not identify an open window"));
    return;
  }
  if (const std::string* requested = params.FindString("windowId")) {
    if (!requested->empty() && FindWindowById(*requested) != browser) {
      std::move(done).Run(
          MakeError(ErrorCode::kNotFound, "window is not open any more"));
      return;
    }
  }

  const ui::BaseWindow* window = browser->GetWindow();
  views::Widget* widget =
      window
          ? views::Widget::GetWidgetForNativeWindow(window->GetNativeWindow())
          : nullptr;
  if (!widget) {
    std::move(done).Run(MakeError(ErrorCode::kUnsupported,
                                  "window is not a native Views widget"));
    return;
  }
  ui::Layer* layer = widget->GetLayer();
  ui::Compositor* compositor = widget->GetCompositor();
  if (!layer || !compositor) {
    std::move(done).Run(
        MakeError(ErrorCode::kUnsupported, "window has no compositor layer"));
    return;
  }
  // Answered here rather than by the budget: such a compositor draws nothing.
  if (!widget->IsVisible() || widget->IsMinimized() ||
      !compositor->IsVisible()) {
    std::move(done).Run(MakeError(
        ErrorCode::kConflict,
        "window is hidden, minimised or on another Space and draws no frames"));
    return;
  }
  if (layer->size().IsEmpty()) {
    std::move(done).Run(MakeError(ErrorCode::kConflict,
                                  "window has no laid out surface yet"));
    return;
  }

  base::MakeRefCounted<SnapshotJob>(widget->GetWeakPtr(), WindowIdFor(browser),
                                    std::move(done))
      ->Start();
}

std::optional<ControlResult> ValidateWindowSnapshotParams(
    const ControlParams& params) {
  if (params.contains("format")) {
    const std::string* format = params.FindString("format");
    if (!format || *format != "png") {
      return MakeError(ErrorCode::kInvalidParams, "format must be \"png\"");
    }
  }
  if (params.contains("windowId") && !params.FindString("windowId")) {
    return MakeError(ErrorCode::kInvalidParams, "windowId must be a string");
  }
  return std::nullopt;
}

ControlResult BuildWindowSnapshotResult(std::string window_id,
                                        const SkBitmap& bitmap) {
  if (bitmap.isNull() || bitmap.empty()) {
    return MakeError(ErrorCode::kJobFailed, "the window produced no pixels");
  }
  std::optional<std::vector<uint8_t>> png = gfx::PNGCodec::EncodeBGRASkBitmap(
      bitmap, /*discard_transparency=*/false);
  if (!png || png->empty()) {
    return MakeError(ErrorCode::kInternal, "PNG encoding failed");
  }
  if (png->size() > kMaxSnapshotBytes) {
    return MakeError(
        ErrorCode::kJobFailed,
        "the window picture exceeds 3 MB; make the window smaller");
  }
  base::DictValue value;
  value.Set("windowId", std::move(window_id));
  value.Set("dataBase64", base::Base64Encode(*png));
  value.Set("width", bitmap.width());
  value.Set("height", bitmap.height());
#if BUILDFLAG(IS_MAC)
  // #93: AppKit draws the native material (the NSGlassEffectView window
  // backdrop the docked sidebar rests on) below Chromium's compositor, so the
  // copy holds only the Views veil above it. Say so instead of letting an
  // agent read the sidebar's contrast from the picture.
  value.Set("nativeMaterial", "omitted");
#endif
  return ControlResult::Success(std::move(value));
}

}  // namespace ahoi::control
