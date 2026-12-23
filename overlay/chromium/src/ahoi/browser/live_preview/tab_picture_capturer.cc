// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/tab_picture_capturer.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "media/base/video_frame.h"
#include "media/capture/mojom/video_capture_buffer.mojom.h"
#include "media/capture/mojom/video_capture_types.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"

namespace ahoi::live_preview {
namespace {

constexpr gfx::Size kLargestPicture(1920, 1200);
constexpr base::TimeDelta kFastestPictures = base::Milliseconds(100);
constexpr int kJpegQuality = 85;

// Keeps the shared memory alive and unrecycled until the bitmap is released.
struct FramePinner {
  base::ReadOnlySharedMemoryMapping mapping;
  mojo::PendingRemote<viz::mojom::FrameSinkVideoConsumerFrameCallbacks>
      releaser;
};

std::vector<uint8_t> Encode(const SkBitmap& picture) {
  return gfx::JPEGCodec::Encode(picture, kJpegQuality)
      .value_or(std::vector<uint8_t>());
}

}  // namespace

gfx::Size PictureSizeFor(const gfx::Size& view) {
  if (view.IsEmpty()) {
    return gfx::Size();
  }
  const float scale = std::min(
      {1.0f, static_cast<float>(kLargestPicture.width()) / view.width(),
       static_cast<float>(kLargestPicture.height()) / view.height()});
  gfx::Size size = gfx::ScaleToRoundedSize(view, scale);
  size.SetToMax(gfx::Size(1, 1));
  return size;
}

TabPictureCapturer::TabPictureCapturer(content::WebContents* contents,
                                       PictureCallback on_picture,
                                       base::OnceClosure on_ended)
    : content::WebContentsObserver(contents),
      document_(contents->GetLastCommittedURL().GetWithoutRef()),
      on_picture_(std::move(on_picture)),
      on_ended_(std::move(on_ended)) {}

TabPictureCapturer::~TabPictureCapturer() {
  if (video_) {
    video_->StopAndResetConsumer();
  }
}

void TabPictureCapturer::Start() {
  keep_rendering_ = web_contents()->IncrementCapturerCount(
      gfx::Size(), /*stay_hidden=*/false, /*stay_awake=*/false,
      /*is_activity=*/false);
  RestartVideo();
}

void TabPictureCapturer::OnPictureShown() {
  in_flight_ = false;
  if (std::exchange(missed_change_, false) && video_) {
    video_->RequestRefreshFrame();
  }
}

bool TabPictureCapturer::Leaves(content::NavigationHandle* handle) const {
  return handle->IsInPrimaryMainFrame() &&
         handle->GetURL().GetWithoutRef() != document_;
}

void TabPictureCapturer::DidStartNavigation(content::NavigationHandle* handle) {
  if (Leaves(handle)) {
    End();
  }
}

void TabPictureCapturer::DidRedirectNavigation(
    content::NavigationHandle* handle) {
  if (Leaves(handle)) {
    End();
  }
}

void TabPictureCapturer::DidFinishNavigation(
    content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted()) {
    return;
  }
  if (Leaves(handle) || handle->IsErrorPage()) {
    End();
  } else if (!handle->IsSameDocument()) {
    RestartVideo();
  }
}

void TabPictureCapturer::RenderViewHostChanged(
    content::RenderViewHost* old_host,
    content::RenderViewHost* new_host) {
  // The old surface is gone. DidFinishNavigation() decides about the new one.
  if (video_) {
    video_->StopAndResetConsumer();
    video_.reset();
  }
}

void TabPictureCapturer::PrimaryMainFrameRenderProcessGone(
    base::TerminationStatus status) {
  End();
}

void TabPictureCapturer::PrimaryMainFrameWasResized(bool width_changed) {
  RestartVideo();
}

void TabPictureCapturer::WebContentsDestroyed() {
  End();
}

void TabPictureCapturer::RestartVideo() {
  if (!on_ended_) {
    return;
  }
  if (video_) {
    video_->StopAndResetConsumer();
    video_.reset();
  }
  ++generation_;
  content::RenderWidgetHostView* view =
      web_contents()->GetRenderWidgetHostView();
  const gfx::Size size =
      view ? PictureSizeFor(gfx::ScaleToCeiledSize(
                 view->GetViewBounds().size(), view->GetDeviceScaleFactor()))
           : gfx::Size();
  if (size.IsEmpty()) {
    return;
  }
  video_ = view->CreateVideoCapturer();
  // A protected surface stays black in the picture.
  video_->SetIsSecure(false);
  video_->SetFormat(media::PIXEL_FORMAT_ARGB);
  video_->SetResolutionConstraints(size, size, false);
  video_->SetAutoThrottlingEnabled(false);
  video_->SetMinSizeChangePeriod(base::TimeDelta());
  video_->SetMinCapturePeriod(kFastestPictures);
  video_->Start(this, viz::mojom::BufferFormatPreference::kDefault);
}

void TabPictureCapturer::OnFrameCaptured(
    ::media::mojom::VideoBufferHandlePtr data,
    ::media::mojom::VideoFrameInfoPtr info,
    const gfx::Rect& content_rect,
    mojo::PendingRemote<::viz::mojom::FrameSinkVideoConsumerFrameCallbacks>
        callbacks) {
  mojo::Remote<viz::mojom::FrameSinkVideoConsumerFrameCallbacks> releaser(
      std::move(callbacks));
  if (in_flight_) {
    missed_change_ = true;
    releaser->Done();
    return;
  }
  if (!data->is_read_only_shmem_region()) {
    releaser->Done();
    return;
  }
  base::ReadOnlySharedMemoryMapping mapping =
      data->get_read_only_shmem_region().Map();
  if (!mapping.IsValid() ||
      mapping.size() < media::VideoFrame::AllocationSize(info->pixel_format,
                                                         info->coded_size)) {
    releaser->Done();
    return;
  }
  // Skia wants a mutable pointer; the bitmap is marked immutable below.
  void* const pixels = const_cast<uint8_t*>(mapping.data());
  const SkImageInfo image_info = SkImageInfo::MakeN32(
      content_rect.right(), content_rect.bottom(), kPremul_SkAlphaType,
      info->color_space.ToSkColorSpace());
  const size_t row_bytes =
      media::VideoFrame::RowBytes(media::VideoFrame::Plane::kARGB,
                                  info->pixel_format, info->coded_size.width());
  if (mapping.size() < image_info.computeByteSize(row_bytes)) {
    releaser->Done();
    return;
  }
  SkBitmap frame;
  frame.installPixels(
      image_info, pixels, row_bytes,
      [](void*, void* context) { delete static_cast<FramePinner*>(context); },
      new FramePinner{std::move(mapping), releaser.Unbind()});
  frame.setImmutable();
  SkBitmap picture;
  if (!frame.extractSubset(&picture, gfx::RectToSkIRect(content_rect))) {
    return;
  }
  in_flight_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&Encode, std::move(picture)),
      base::BindOnce(&TabPictureCapturer::OnEncoded, weak_factory_.GetWeakPtr(),
                     generation_));
}

void TabPictureCapturer::OnEncoded(uint64_t generation,
                                   std::vector<uint8_t> jpeg) {
  if (!on_ended_) {
    return;
  }
  if (generation != generation_ || jpeg.empty()) {
    missed_change_ = true;
    OnPictureShown();
    return;
  }
  on_picture_.Run(std::move(jpeg));
}

void TabPictureCapturer::End() {
  if (video_) {
    video_->StopAndResetConsumer();
    video_.reset();
  }
  weak_factory_.InvalidateWeakPtrs();
  if (on_ended_) {
    std::move(on_ended_).Run();
  }
}

}  // namespace ahoi::live_preview
