// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_AUTO_PIP_POLICY_H_
#define AHOI_BROWSER_MEDIA_AUTO_PIP_POLICY_H_

// Ahoi's rules for Chromium's automatic picture-in-picture (P6, #64). The
// patch 0160-ahoi-auto-pip-global-switch.patch applies them inside
// AutoPictureInPictureTabHelper and AutoPipSettingHelper; Chromium keeps owning
// the media eligibility (audible, playing, audio focus, safe URL) and the
// content setting store.
//
// - The default of ContentSettingsType::AUTO_PICTURE_IN_PICTURE is the global
//   switch (Settings > Privacy > Site settings > Automatic picture-in-picture),
//   on unless the user turns it off. "Ask" never reaches the user: a stored
//   "ask" (the upstream default or an old profile) counts as allowed, so no
//   site shows a per-site prompt. An explicit "block", globally or per site,
//   is respected.
// - Only audible tabs qualify; a tab the user muted counts as silent.
// - Closing the floating window never pauses the video.
// - After the floating window closed while its tab is in the background, the
//   tab does not open a new one until it has been in the foreground again.

namespace ahoi::auto_pip {

// Chromium's tri-state content setting, reduced to what the policy needs.
enum class SiteSetting {
  kAllow,
  kAsk,
  kBlock,
};

// The setting Chromium should act on. Only "ask" changes: the global switch
// replaces the per-site question.
SiteSetting EffectiveSiteSetting(SiteSetting stored);

// Whether the tab counts as audible for automatic picture-in-picture: it
// played sound recently and the user has not muted it. Silent and muted tabs
// trigger nothing.
bool CountsAsAudible(bool recently_audible, bool muted);

// Whether closing the floating window from its own UI (close button,
// keyboard, window close) pauses the video. Always false in Ahoi.
bool ShouldPauseWhenWindowCloses();

// Remembers that the user closed an automatic floating window while its tab
// stayed in the background, so the same background period does not reopen
// it (for example when the closing window changes the browser window's
// occlusion state).
class ReentryGuard {
 public:
  // The floating window of this tab closed. `was_automatic` is true for an
  // automatic window; `tab_active_and_visible` is true when the tab was in
  // the foreground at that moment (Chromium closes the automatic window
  // itself on return, which must not block the next background period).
  void OnWindowClosed(bool was_automatic, bool tab_active_and_visible);

  // The tab is in the foreground of a visible window again.
  void OnTabActiveAndVisible();

  // True while an automatic entry must not happen.
  bool ShouldSuppressAutoEnter() const { return suppressed_; }

 private:
  bool suppressed_ = false;
};

}  // namespace ahoi::auto_pip

#endif  // AHOI_BROWSER_MEDIA_AUTO_PIP_POLICY_H_
