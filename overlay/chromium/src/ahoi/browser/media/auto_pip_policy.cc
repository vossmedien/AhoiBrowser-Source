// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media/auto_pip_policy.h"

namespace ahoi::auto_pip {

SiteSetting EffectiveSiteSetting(SiteSetting stored) {
  return stored == SiteSetting::kAsk ? SiteSetting::kAllow : stored;
}

bool CountsAsAudible(bool recently_audible, bool muted) {
  return recently_audible && !muted;
}

bool ShouldPauseWhenWindowCloses() {
  return false;
}

void ReentryGuard::OnWindowClosed(bool was_automatic,
                                  bool tab_active_and_visible) {
  if (was_automatic && !tab_active_and_visible) {
    suppressed_ = true;
  }
}

void ReentryGuard::OnTabActiveAndVisible() {
  suppressed_ = false;
}

}  // namespace ahoi::auto_pip
