// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/playback_signal_observer.h"

#include "ahoi/browser/media_handoff/media_handoff_notice.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "third_party/blink/public/common/use_counter/use_counter_feature.h"
#include "third_party/blink/public/mojom/use_counter/metrics/web_feature.mojom.h"
#include "third_party/blink/public/mojom/use_counter/use_counter_feature.mojom.h"

namespace ahoi::media_handoff {

PlaybackSignalObserver::PlaybackSignalObserver() = default;
PlaybackSignalObserver::~PlaybackSignalObserver() = default;

const char* PlaybackSignalObserver::GetObserverName() const {
  return "AhoiPlaybackSignalObserver";
}

page_load_metrics::PageLoadMetricsObserver::ObservePolicy
PlaybackSignalObserver::OnFencedFramesStart(
    content::NavigationHandle* handle,
    const GURL& currently_committed_url) {
  // Signals of a fenced frame count for the page that embeds it.
  return FORWARD_OBSERVING;
}

page_load_metrics::PageLoadMetricsObserver::ObservePolicy
PlaybackSignalObserver::OnPrerenderStart(content::NavigationHandle* handle,
                                         const GURL& currently_committed_url) {
  // Signals only count once the page is shown in the primary main frame
  // (checked below), so an activated prerender is still detected.
  return CONTINUE_OBSERVING;
}

void PlaybackSignalObserver::OnFeaturesUsageObserved(
    content::RenderFrameHost* rfh,
    const std::vector<blink::UseCounterFeature>& features) {
  // Ad or fingerprinting frames of other sites must not combine with the
  // page's own signals; only frames of the main frame's site count.
  if (!rfh || !net::registry_controlled_domains::SameDomainOrHost(
                  rfh->GetLastCommittedOrigin(),
                  rfh->GetOutermostMainFrame()->GetLastCommittedOrigin(),
                  net::registry_controlled_domains::
                      INCLUDE_PRIVATE_REGISTRIES)) {
    return;
  }
  for (const blink::UseCounterFeature& feature : features) {
    if (feature.type() != blink::mojom::UseCounterFeatureType::kWebFeature) {
      continue;
    }
    const auto value = static_cast<blink::mojom::WebFeature>(feature.value());
    key_system_rejected_ |=
        value == blink::mojom::WebFeature::kAhoiUnsupportedKeySystemRequest;
    media_failed_ |=
        value == blink::mojom::WebFeature::kAhoiEncryptedMediaWithoutKeys ||
        value == blink::mojom::WebFeature::kAhoiMediaUnsupported;
  }
  if (reported_ || !key_system_rejected_ || !media_failed_ ||
      !rfh->GetOutermostMainFrame()->IsInPrimaryMainFrame()) {
    return;
  }
  reported_ = true;
  if (MediaHandoffNotice* notice = MediaHandoffNotice::FromWebContents(
          content::WebContents::FromRenderFrameHost(rfh))) {
    notice->OnUnsupportedPlayback();
  }
}

}  // namespace ahoi::media_handoff
