// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_THUMBNAIL_CACHE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_THUMBNAIL_CACHE_H_

#include <memory>
#include <optional>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "components/split_tabs/split_tab_id.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"

namespace tabs {
class TabInterface;
}

namespace ahoi::sidebar {

// Keeps Chromium's already-captured tab thumbnail decoded before a native drag
// begins. It observes Chromium's existing hover-card image pipeline and never
// captures or decodes synchronously from a drag callback.
class CachedTabThumbnail final {
 public:
  explicit CachedTabThumbnail(base::RepeatingClosure image_changed_callback);
  CachedTabThumbnail(const CachedTabThumbnail&) = delete;
  CachedTabThumbnail& operator=(const CachedTabThumbnail&) = delete;
  ~CachedTabThumbnail();

  void Observe(tabs::TabInterface* tab);
  void Refresh(tabs::TabInterface* tab);
  // Releases Chromium's ThumbnailImage::Subscription while keeping the already
  // decoded preview image until the next lazy hover/drag resumes observation.
  void PauseSubscription();
  bool is_subscribed() const { return subscription_ != nullptr; }
  // True when paused and the underlying ThumbnailImage was cleared or replaced
  // since the cached image was decoded.
  bool IsStaleWhilePaused() const;
  const gfx::ImageSkia& image() const;

  // Returns true when `tab` must be captured again before its image is shown:
  // nothing is cached, `tab` is a visible split pane, or its image was
  // published for another split membership or viewport size. A stale image is
  // dropped at once, and a republication of its data is ignored until a new
  // capture arrives, so a pane never shows the page geometry from before a
  // split or a resize. Visible splits always need one native copy per hover: a
  // late pre-split publication has no capture-time geometry we can validate.
  bool NeedsFreshCapture(tabs::TabInterface* tab);

 private:
  // The pane geometry a published image was captured for.
  struct Presentation {
    std::optional<split_tabs::SplitTabId> split;
    gfx::Size viewport;

    bool operator==(const Presentation&) const = default;
  };

  static Presentation GetPresentation(tabs::TabInterface* tab);

  void ObserveImpl(tabs::TabInterface* tab, bool force_refresh);
  void OnThumbnailAvailable(gfx::ImageSkia image);

  const base::RepeatingClosure image_changed_callback_;
  base::WeakPtr<tabs::TabInterface> tab_;
  scoped_refptr<ThumbnailImage> thumbnail_;
  std::unique_ptr<ThumbnailImage::Subscription> subscription_;
  gfx::ImageSkia image_;
  // The capture `image_` was decoded from, and the geometry recorded when
  // that capture was first published. A republication keeps both.
  ThumbnailImage::CompressedThumbnailData image_data_;
  std::optional<Presentation> presentation_;
  bool stale_ = false;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_THUMBNAIL_CACHE_H_
