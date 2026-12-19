// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::sidebar {

CachedTabThumbnail::CachedTabThumbnail(
    base::RepeatingClosure image_changed_callback)
    : image_changed_callback_(std::move(image_changed_callback)) {}

CachedTabThumbnail::~CachedTabThumbnail() = default;

void CachedTabThumbnail::Observe(tabs::TabInterface* tab) {
  ObserveImpl(tab, false);
}

void CachedTabThumbnail::Refresh(tabs::TabInterface* tab) {
  ObserveImpl(tab, true);
}

void CachedTabThumbnail::PauseSubscription() {
  subscription_.reset();
}

bool CachedTabThumbnail::IsStaleWhilePaused() const {
  if (subscription_ || !thumbnail_) {
    return false;
  }
  if (thumbnail_->has_data()) {
    return thumbnail_->data() != image_data_;
  }
  return !image_.isNull() || image_data_ != nullptr;
}

const gfx::ImageSkia& CachedTabThumbnail::image() const {
  if (!subscription_ && thumbnail_ &&
      (!thumbnail_->has_data() || thumbnail_->data() != image_data_)) {
    static const base::NoDestructor<gfx::ImageSkia> kEmpty;
    return *kEmpty;
  }
  return image_;
}

bool CachedTabThumbnail::NeedsFreshCapture(tabs::TabInterface* tab) {
  if (thumbnail_ && !thumbnail_->has_data()) {
    const bool had_image = !image_.isNull();
    image_ = gfx::ImageSkia();
    image_data_ = nullptr;
    presentation_.reset();
    stale_ = false;
    if (had_image) {
      image_changed_callback_.Run();
    }
    return true;
  }
  // Only a visible surface with a size can be copied again; a hidden or
  // crashed tab keeps the image of its last visible geometry.
  content::WebContents* const contents = tab ? tab->GetContents() : nullptr;
  if (contents && contents->GetVisibility() == content::Visibility::VISIBLE) {
    const Presentation current = GetPresentation(tab);
    if (!current.viewport.IsEmpty() && current.split && thumbnail_) {
      // Publication can finish after the split even though the surface was
      // copied before it. Chromium supplies no capture-time geometry here.
      // Take one native copy per visible split hover instead of trusting that
      // publication-time size. ClearData also cancels pending JPEG work; the
      // caller's native capture cancels earlier surface-copy requests.
      thumbnail_->ClearData();
      image_ = gfx::ImageSkia();
      stale_ = true;
      image_changed_callback_.Run();
      return true;
    }
  }
  if (image().isNull() || image().size().IsEmpty()) {
    return true;
  }
  if (!contents || contents->GetVisibility() != content::Visibility::VISIBLE) {
    return false;
  }
  const Presentation current = GetPresentation(tab);
  if (current.viewport.IsEmpty() || presentation_ == current) {
    return false;
  }
  // Chromium captures a visible pane only when it is backgrounded, so the
  // image cached before a split or resize would otherwise stay on screen.
  // The callback also drops the saved snapshot taken from the stale image.
  image_ = gfx::ImageSkia();
  stale_ = true;
  image_changed_callback_.Run();
  return true;
}

// static
CachedTabThumbnail::Presentation CachedTabThumbnail::GetPresentation(
    tabs::TabInterface* tab) {
  content::WebContents* const contents = tab ? tab->GetContents() : nullptr;
  // Match the source size ThumbnailTabHelper copies from.
  content::RenderWidgetHostView* const view =
      contents ? contents->GetRenderWidgetHostView() : nullptr;
  return {.split = tab ? tab->GetSplit() : std::nullopt,
          .viewport = view ? view->GetViewBounds().size() : gfx::Size()};
}

void CachedTabThumbnail::ObserveImpl(tabs::TabInterface* tab,
                                     bool force_refresh) {
  ThumbnailTabHelper* helper =
      tab && tab->GetContents() ? ThumbnailTabHelper::From(tab) : nullptr;
  scoped_refptr<ThumbnailImage> thumbnail =
      helper ? helper->thumbnail() : nullptr;
  tab_ = tab ? tab->GetWeakPtr() : nullptr;
  if (thumbnail == thumbnail_ && !force_refresh) {
    if (subscription_) {
      return;
    }
    if (!thumbnail_) {
      return;
    }
    const ThumbnailImage::CompressedThumbnailData current_data =
        thumbnail_->data();
    const bool had_image = !image_.isNull();
    bool needs_decode = !stale_ && (image_.isNull() || image_.size().IsEmpty());
    if (!current_data) {
      image_ = gfx::ImageSkia();
      image_data_ = nullptr;
      presentation_.reset();
      stale_ = false;
      needs_decode = false;
    } else if (current_data != image_data_) {
      image_ = gfx::ImageSkia();
      presentation_.reset();
      stale_ = false;
      needs_decode = true;
    }
    subscription_ = thumbnail_->Subscribe();
    subscription_->SetUncompressedImageCallback(base::BindRepeating(
        &CachedTabThumbnail::OnThumbnailAvailable, base::Unretained(this)));
    if (had_image && image_.isNull()) {
      image_changed_callback_.Run();
    }
    if (needs_decode) {
      thumbnail_->RequestThumbnailImage();
    }
    return;
  }

  subscription_.reset();
  if (thumbnail != thumbnail_) {
    thumbnail_ = std::move(thumbnail);
    image_ = gfx::ImageSkia();
    // A capture that predates this observer has no known geometry; its first
    // publication is shown but recaptured once the tab is hovered visibly.
    image_data_ = thumbnail_ ? thumbnail_->data() : nullptr;
    presentation_.reset();
    stale_ = false;
  }
  if (!thumbnail_) {
    image_changed_callback_.Run();
    return;
  }

  subscription_ = thumbnail_->Subscribe();
  // A size hint crops the renderer viewport before the callback. Keep the
  // complete capture for hover. Only drag cards crop in PrepareThumbnail().
  subscription_->SetUncompressedImageCallback(base::BindRepeating(
      &CachedTabThumbnail::OnThumbnailAvailable, base::Unretained(this)));
  thumbnail_->RequestThumbnailImage();
}

void CachedTabThumbnail::OnThumbnailAvailable(gfx::ImageSkia image) {
  // An empty publication is an explicit privacy invalidation during
  // navigation. Clear immediately instead of showing the previous origin's
  // frame while the new page is still producing its first thumbnail. The
  // subscription remains alive and will publish the replacement later.
  ThumbnailImage::CompressedThumbnailData data =
      thumbnail_ ? thumbnail_->data() : nullptr;
  if (image.isNull()) {
    data = nullptr;
  } else if (data && data == image_data_) {
    if (stale_) {
      // A republication of the capture NeedsFreshCapture() dropped.
      return;
    }
  } else {
    // Only a new capture shows the current geometry; a republication, e.g.
    // from Refresh() right after a split, must not adopt it.
    presentation_ = GetPresentation(tab_.get());
  }
  if (!data) {
    presentation_.reset();
  }
  image_data_ = std::move(data);
  stale_ = false;
  image_ = std::move(image);
  image_changed_callback_.Run();
}

}  // namespace ahoi::sidebar
