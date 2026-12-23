// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_PREVIEW_VIEWER_H_
#define AHOI_BROWSER_LIVE_PREVIEW_PREVIEW_VIEWER_H_

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_link.h"
#include "ahoi/browser/live_preview/live_preview_protocol.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/uuid.h"

namespace ahoi::live_preview {

enum class ViewerState {
  kIdle,
  kSearching,
  kAsking,
  kLive,
  kDenied,
  kPageGone,
  kStopped,
  kBusy,
  // The other Mac is off, in another network or does not show tabs.
  kUnreachable,
};

// Asks another Mac of the user for one of its tabs and receives its pictures.
class PreviewViewer {
 public:
  using StateCallback = base::RepeatingCallback<void(ViewerState)>;
  using PictureCallback = base::RepeatingCallback<void(std::vector<uint8_t>)>;
  using SearchFunction = base::RepeatingCallback<std::unique_ptr<LinkSearch>(
      base::RepeatingCallback<bool(std::string_view)> matches,
      base::OnceCallback<void(std::unique_ptr<Link>)> on_found)>;

  PreviewViewer(const LinkKey& key,
                const base::Uuid& source_device_id,
                const Request& request,
                SearchFunction search,
                StateCallback on_state,
                PictureCallback on_picture);
  PreviewViewer(const PreviewViewer&) = delete;
  PreviewViewer& operator=(const PreviewViewer&) = delete;
  ~PreviewViewer();

  void Start();
  void OnPictureShown();
  ViewerState state() const { return state_; }

 private:
  void OnFound(std::unique_ptr<Link> link);
  void OnMessage(Message message);
  void OnClosed();
  // Ends the connection for every state that is not running.
  void SetState(ViewerState state);

  const LinkKey key_;
  const base::Uuid source_device_id_;
  const Request request_;
  const SearchFunction search_function_;
  const StateCallback on_state_;
  const PictureCallback on_picture_;
  ViewerState state_ = ViewerState::kIdle;
  std::unique_ptr<LinkSearch> search_;
  std::unique_ptr<Link> link_;
  base::OneShotTimer timeout_;
  base::WeakPtrFactory<PreviewViewer> weak_factory_{this};
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_PREVIEW_VIEWER_H_
