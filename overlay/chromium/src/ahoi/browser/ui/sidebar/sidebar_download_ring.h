// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOWNLOAD_RING_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOWNLOAD_RING_H_

#include <cstdint>
#include <optional>

#include "base/containers/span.h"

namespace content {
class DownloadManager;
}

namespace views {
class Button;
}

namespace ahoi::sidebar {

// One running download. `total` is zero while the server did not name a size.
struct DownloadProgress {
  int64_t received = 0;
  int64_t total = 0;
};

// What the ring around the downloads button shows for everything that runs.
struct DownloadRingState {
  int count = 0;
  // 0 to 1, or nothing when at least one size is unknown.
  std::optional<double> fraction;
  // Turns with the received data while the size is unknown, so the ring moves
  // exactly when something arrives and needs no animation of its own.
  double turn = 0;

  friend bool operator==(const DownloadRingState&,
                         const DownloadRingState&) = default;
};

DownloadRingState DownloadRingStateFor(
    base::span<const DownloadProgress> running);

// Draws the ring on top of `button` for the downloads of `manager` and adds the
// progress to the name of the button. The ring belongs to the button.
void AddDownloadRing(views::Button* button, content::DownloadManager* manager);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOWNLOAD_RING_H_
