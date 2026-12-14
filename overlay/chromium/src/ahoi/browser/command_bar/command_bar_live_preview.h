// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_LIVE_PREVIEW_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_LIVE_PREVIEW_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"

class Profile;

namespace content {
class WebContents;
}

namespace views {
class View;
}

namespace ahoi {

// A live, scaled-down rendering of a page the browser has no thumbnail for
// (a website suggestion or history entry), shown in the command bar's preview
// card. One hidden page per command bar, in its own unique off-the-record
// profile: no cookies, storage or history of the user's profile are read or
// written, popups, dialogs, downloads and audio are suppressed, and the page
// is only loaded once the preview card actually opens for a row.
class CommandBarLivePreview final : public content::WebContentsObserver,
                                    public content::WebContentsDelegate {
 public:
  // The page lays out at desktop width and is shown at 25 %.
  static constexpr double kZoomFactor = 0.25;

  static bool CanPreview(const GURL& url);

  CommandBarLivePreview(Profile* profile, base::RepeatingClosure on_ready);
  CommandBarLivePreview(const CommandBarLivePreview&) = delete;
  CommandBarLivePreview& operator=(const CommandBarLivePreview&) = delete;
  ~CommandBarLivePreview() override;

  // Loads `url` unless it is already the current page.
  void Load(const GURL& url);
  // The page for `url` has painted something worth showing.
  bool IsReadyFor(const GURL& url) const;
  // A passive view that shows the page (never takes input).
  std::unique_ptr<views::View> CreateView();

 private:
  // content::WebContentsObserver:
  void DidFirstVisuallyNonEmptyPaint() override;
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override;

  // content::WebContentsDelegate:
  void CanDownload(const GURL& url,
                   const std::string& request_method,
                   base::OnceCallback<void(bool)> callback) override;
  bool IsWebContentsCreationOverridden(
      content::RenderFrameHost* opener,
      content::SiteInstance* source_site_instance,
      content::mojom::WindowContainerType window_container_type,
      const GURL& opener_url,
      const std::string& frame_name,
      const GURL& target_url) override;
  bool ShouldSuppressDialogs(content::WebContents* source) override;

  raw_ptr<Profile> otr_profile_ = nullptr;
  std::unique_ptr<content::WebContents> contents_;
  GURL url_;
  bool ready_ = false;
  base::RepeatingClosure on_ready_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_LIVE_PREVIEW_H_
