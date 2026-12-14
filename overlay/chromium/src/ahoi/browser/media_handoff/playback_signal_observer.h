// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_PLAYBACK_SIGNAL_OBSERVER_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_PLAYBACK_SIGNAL_OBSERVER_H_

#include <vector>

#include "components/page_load_metrics/browser/page_load_metrics_observer.h"

namespace ahoi::media_handoff {

// Detection for pages that are not on the service list (ADR 0014, plan V1.3).
// Blink counts Ahoi use counters: kAhoiUnsupportedKeySystemRequest when a
// page's requestMediaKeySystemAccess for a key system other than Clear Key is
// rejected; kAhoiEncryptedMediaWithoutKeys when a media element meets
// protected media (an `encrypted` event) without MediaKeys, for every codec;
// and kAhoiMediaUnsupported when a media element or MediaSource rejects the
// page's media as unsupported. The rejected key system together with one of
// the two media signals shows the notice: a key-system probe alone (YouTube)
// or a broken video alone does not. Only the counters reach the browser; no
// page content leaves the renderer.
class PlaybackSignalObserver final
    : public page_load_metrics::PageLoadMetricsObserver {
 public:
  PlaybackSignalObserver();
  PlaybackSignalObserver(const PlaybackSignalObserver&) = delete;
  PlaybackSignalObserver& operator=(const PlaybackSignalObserver&) = delete;
  ~PlaybackSignalObserver() override;

  // page_load_metrics::PageLoadMetricsObserver:
  const char* GetObserverName() const override;
  ObservePolicy OnFencedFramesStart(content::NavigationHandle* handle,
                                    const GURL& currently_committed_url) override;
  ObservePolicy OnPrerenderStart(content::NavigationHandle* handle,
                                 const GURL& currently_committed_url) override;
  void OnFeaturesUsageObserved(
      content::RenderFrameHost* rfh,
      const std::vector<blink::UseCounterFeature>& features) override;

 private:
  bool key_system_rejected_ = false;
  bool media_failed_ = false;
  bool reported_ = false;
};

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_PLAYBACK_SIGNAL_OBSERVER_H_
