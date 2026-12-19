// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_NOTICE_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_NOTICE_H_

#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace ahoi::media_handoff {

// Shows the in-tab notice "This page needs protected video (DRM). Open in
// Safari?" (ADR 0014): right after a page of a known DRM service commits, and
// for any other page once it asked for a key system Ahoi lacks and then met
// protected media or failed to play (PlaybackSignalObserver). A site on the "Nicht mehr fragen" list gets no
// notice. Reads only the committed address; no page content is inspected.
//
// A failed Apple Store checkout (#90) gets its own notice "Continue in Safari",
// with a hint that the bag does not come along; it also reads the
// navigation's redirect chain and HTTP status.
class MediaHandoffNotice
    : public content::WebContentsObserver,
      public content::WebContentsUserData<MediaHandoffNotice> {
 public:
  MediaHandoffNotice(const MediaHandoffNotice&) = delete;
  MediaHandoffNotice& operator=(const MediaHandoffNotice&) = delete;
  ~MediaHandoffNotice() override;

  // Both detection signals were seen for the current primary page.
  void OnUnsupportedPlayback();

 private:
  friend class content::WebContentsUserData<MediaHandoffNotice>;
  explicit MediaHandoffNotice(content::WebContents* contents);

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override;

  void MaybeShow();

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_NOTICE_H_
