// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_TAB_PICTURE_CAPTURER_H_
#define AHOI_BROWSER_LIVE_PREVIEW_TAB_PICTURE_CAPTURER_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "components/viz/host/client_frame_sink_video_capturer.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace ahoi::live_preview {

// The size a page of `view` pixels is sent in: never enlarged, at most
// 1920 x 1200, same proportions.
gfx::Size PictureSizeFor(const gfx::Size& view);

// Pictures of the page area of one tab, also while the tab is in the
// background. Bound to the document the user agreed to show: a navigation to
// another address ends it before the next picture, a reload continues it.
class TabPictureCapturer final : public content::WebContentsObserver,
                                 public viz::mojom::FrameSinkVideoConsumer {
 public:
  using PictureCallback = base::RepeatingCallback<void(std::vector<uint8_t>)>;

  // `on_ended` runs at most once and may destroy the capturer.
  TabPictureCapturer(content::WebContents* contents,
                     PictureCallback on_picture,
                     base::OnceClosure on_ended);
  TabPictureCapturer(const TabPictureCapturer&) = delete;
  TabPictureCapturer& operator=(const TabPictureCapturer&) = delete;
  ~TabPictureCapturer() override;

  void Start();
  // One picture is on the way at a time. Changes in between are merged.
  void OnPictureShown();

 private:
  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override;
  void DidRedirectNavigation(content::NavigationHandle* handle) override;
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void RenderViewHostChanged(content::RenderViewHost* old_host,
                             content::RenderViewHost* new_host) override;
  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override;
  void PrimaryMainFrameWasResized(bool width_changed) override;
  void WebContentsDestroyed() override;

  // viz::mojom::FrameSinkVideoConsumer:
  void OnFrameCaptured(
      ::media::mojom::VideoBufferHandlePtr data,
      ::media::mojom::VideoFrameInfoPtr info,
      const gfx::Rect& content_rect,
      mojo::PendingRemote<::viz::mojom::FrameSinkVideoConsumerFrameCallbacks>
          callbacks) override;
  void OnNewCaptureVersion(
      const media::CaptureVersion& capture_version) override {}
  void OnFrameWithEmptyRegionCapture() override {}
  void OnStopped() override {}
  void OnLog(const std::string& message) override {}

  bool Leaves(content::NavigationHandle* handle) const;
  void RestartVideo();
  void OnEncoded(uint64_t generation, std::vector<uint8_t> jpeg);
  void End();

  const GURL document_;
  PictureCallback on_picture_;
  base::OnceClosure on_ended_;
  base::ScopedClosureRunner keep_rendering_;
  std::unique_ptr<viz::ClientFrameSinkVideoCapturer> video_;
  // Pictures of an older document or size are dropped after encoding.
  uint64_t generation_ = 0;
  bool in_flight_ = false;
  bool missed_change_ = false;
  base::WeakPtrFactory<TabPictureCapturer> weak_factory_{this};
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_TAB_PICTURE_CAPTURER_H_
