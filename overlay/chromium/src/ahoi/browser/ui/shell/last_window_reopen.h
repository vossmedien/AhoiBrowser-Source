// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_H_
#define AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_H_

#include <cstdint>
#include <map>
#include <optional>

#include "base/files/file_path.h"

namespace ahoi::last_window {

// R27 "Letztes Fenster schließen behält die Tabs" (issue #81) as a pure state
// machine, keyed by Profile path because Chromium destroys a Profile after
// its last window closes and loads a new object for the next one.
//
// When the last normal window of a Profile closes while the application keeps
// running, and Chromium's TabRestoreService recorded that window, the next
// plain "new window" request for the Profile (Dock click, ⌘N, the Dock menu's
// "Neues Fenster") brings exactly that entry back with its pages instead of
// opening an empty one. The entry is kept by its id, so an app or popup
// window closed later, which records an entry of its own, is never restored
// in its place. Any window of the Profile that opens in between, by any path,
// ends the offer, so an entry is never restored twice or over a newer window.
// A cold start after quitting stays with the startup policy
// (session/startup_policy.h, issue #68); nothing here runs then.
class ReopenTracker {
 public:
  ReopenTracker();
  ReopenTracker(const ReopenTracker&) = delete;
  ReopenTracker& operator=(const ReopenTracker&) = delete;
  ~ReopenTracker();

  // A normal window of `profile_path` closed. `was_last_window` is true when
  // no other normal window of the Profile is open, `restore_entry_id` names
  // the restore service's entry for exactly this window (none when nothing
  // was recorded), and `quitting` is true while the application shuts down.
  void OnWindowClosed(const base::FilePath& profile_path,
                      bool was_last_window,
                      std::optional<int32_t> restore_entry_id,
                      bool quitting);

  // A normal window of `profile_path` opened by any path.
  void OnWindowOpened(const base::FilePath& profile_path);

  // The recorded entry id, exactly once after a qualifying close; the caller
  // then restores that entry instead of creating an empty window.
  std::optional<int32_t> ConsumeRestoreOnReopen(
      const base::FilePath& profile_path);

  bool HasPendingRestoreForTesting(const base::FilePath& profile_path) const {
    return pending_.contains(profile_path);
  }

 private:
  std::map<base::FilePath, int32_t> pending_;
};

}  // namespace ahoi::last_window

#endif  // AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_H_
