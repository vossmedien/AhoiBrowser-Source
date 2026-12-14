// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_live_preview.h"

#include <utility>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_destroyer.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/base/page_transition_types.h"
#include "ui/views/controls/webview/webview.h"

namespace ahoi {

// static
bool CommandBarLivePreview::CanPreview(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.has_username() &&
         !url.has_password();
}

CommandBarLivePreview::CommandBarLivePreview(Profile* profile,
                                             base::RepeatingClosure on_ready)
    : on_ready_(std::move(on_ready)) {
  if (profile) {
    otr_profile_ = profile->GetOriginalProfile()->GetOffTheRecordProfile(
        Profile::OTRProfileID::CreateUnique("Ahoi::CommandBarPreview"),
        /*create_if_needed=*/true);
  }
}

CommandBarLivePreview::~CommandBarLivePreview() {
  Observe(nullptr);
  contents_.reset();
  if (otr_profile_) {
    ProfileDestroyer::DestroyOTRProfileWhenAppropriate(otr_profile_.get());
  }
}

void CommandBarLivePreview::Load(const GURL& url) {
  if (!otr_profile_ || !CanPreview(url) || url == url_) {
    return;
  }
  url_ = url;
  ready_ = false;
  if (!contents_) {
    content::WebContents::CreateParams params(otr_profile_.get());
    contents_ = content::WebContents::Create(params);
    contents_->SetDelegate(this);
    contents_->SetAudioMuted(true);
    Observe(contents_.get());
  }
  content::NavigationController::LoadURLParams load(url_);
  load.transition_type = ui::PAGE_TRANSITION_LINK;
  contents_->GetController().LoadURLWithParams(load);
}

bool CommandBarLivePreview::IsReadyFor(const GURL& url) const {
  return contents_ && ready_ && url == url_;
}

std::unique_ptr<views::View> CommandBarLivePreview::CreateView() {
  if (!contents_) {
    return nullptr;
  }
  auto web_view = std::make_unique<views::WebView>(nullptr);
  web_view->SetWebContents(contents_.get());
  web_view->SetCanProcessEventsWithinSubtree(false);
  return web_view;
}

void CommandBarLivePreview::DidFirstVisuallyNonEmptyPaint() {
  if (ready_) {
    return;
  }
  ready_ = true;
  if (on_ready_) {
    on_ready_.Run();
  }
}

void CommandBarLivePreview::DidFinishNavigation(
    content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted()) {
    return;
  }
  // Desktop layout at a quarter of its size: the whole first screen fits.
  content::HostZoomMap::GetForWebContents(contents_.get())
      ->SetTemporaryZoomLevel(
          handle->GetRenderFrameHost()->GetGlobalId(),
          blink::ZoomFactorToZoomLevel(kZoomFactor));
}

void CommandBarLivePreview::PrimaryMainFrameRenderProcessGone(
    base::TerminationStatus status) {
  // A crashed preview is simply not shown; the next row starts over.
  ready_ = false;
  url_ = GURL();
}

void CommandBarLivePreview::CanDownload(
    const GURL& url,
    const std::string& request_method,
    base::OnceCallback<void(bool)> callback) {
  std::move(callback).Run(false);
}

bool CommandBarLivePreview::IsWebContentsCreationOverridden(
    content::RenderFrameHost* opener,
    content::SiteInstance* source_site_instance,
    content::mojom::WindowContainerType window_container_type,
    const GURL& opener_url,
    const std::string& frame_name,
    const GURL& target_url) {
  // No popups or new windows from a preview.
  return true;
}

bool CommandBarLivePreview::ShouldSuppressDialogs(
    content::WebContents* source) {
  return true;
}

}  // namespace ahoi
