// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/preview_viewer.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"

namespace ahoi::live_preview {
namespace {

// A device that does not share the key simply never answers.
constexpr base::TimeDelta kSearchTimeout = base::Seconds(12);
// Longer than the question on the other Mac stays open.
constexpr base::TimeDelta kAnswerTimeout = base::Seconds(130);

ViewerState FromLinkState(LinkState state) {
  switch (state) {
    case LinkState::kAsking:
      return ViewerState::kAsking;
    case LinkState::kLive:
      return ViewerState::kLive;
    case LinkState::kDenied:
      return ViewerState::kDenied;
    case LinkState::kPageGone:
      return ViewerState::kPageGone;
    case LinkState::kStopped:
      return ViewerState::kStopped;
    case LinkState::kBusy:
      return ViewerState::kBusy;
  }
}

}  // namespace

PreviewViewer::PreviewViewer(const LinkKey& key,
                             const base::Uuid& source_device_id,
                             const Request& request,
                             SearchFunction search,
                             StateCallback on_state,
                             PictureCallback on_picture)
    : key_(key),
      source_device_id_(source_device_id),
      request_(request),
      search_function_(std::move(search)),
      on_state_(std::move(on_state)),
      on_picture_(std::move(on_picture)) {}

PreviewViewer::~PreviewViewer() = default;

void PreviewViewer::Start() {
  if (state_ != ViewerState::kIdle) {
    return;
  }
  state_ = ViewerState::kSearching;
  timeout_.Start(
      FROM_HERE, kSearchTimeout,
      base::BindOnce(&PreviewViewer::SetState, base::Unretained(this),
                     ViewerState::kUnreachable));
  search_ = search_function_.Run(
      base::BindRepeating(
          [](const LinkKey& key, const base::Uuid& device,
             std::string_view name) {
            return IsServiceNameOf(name, key, device, base::Time::Now());
          },
          key_, source_device_id_),
      base::BindOnce(&PreviewViewer::OnFound, weak_factory_.GetWeakPtr()));
  on_state_.Run(state_);
}

void PreviewViewer::OnPictureShown() {
  if (state_ == ViewerState::kLive && link_) {
    link_->Send(EncodeMessage(MessageType::kFrameShown, {}));
  }
}

void PreviewViewer::OnFound(std::unique_ptr<Link> link) {
  if (state_ != ViewerState::kSearching || link_) {
    return;
  }
  link_ = std::move(link);
  link_->Start(
      base::BindRepeating(&PreviewViewer::OnMessage,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&PreviewViewer::OnClosed, weak_factory_.GetWeakPtr()));
  link_->Send(EncodeRequest(request_));
}

void PreviewViewer::OnMessage(Message message) {
  if (message.type == MessageType::kFrame && state_ == ViewerState::kLive) {
    on_picture_.Run(std::move(message.payload));  // May destroy `this`.
    return;
  }
  const std::optional<LinkState> state = message.type == MessageType::kState
                                             ? DecodeState(message.payload)
                                             : std::nullopt;
  if (!state) {
    SetState(ViewerState::kStopped);
    return;
  }
  if (*state == LinkState::kAsking) {
    timeout_.Start(
        FROM_HERE, kAnswerTimeout,
        base::BindOnce(&PreviewViewer::SetState, base::Unretained(this),
                       ViewerState::kUnreachable));
  } else {
    timeout_.Stop();
  }
  SetState(FromLinkState(*state));
}

void PreviewViewer::OnClosed() {
  SetState(state_ == ViewerState::kLive ? ViewerState::kStopped
                                        : ViewerState::kUnreachable);
}

void PreviewViewer::SetState(ViewerState state) {
  if (state_ == state) {
    return;
  }
  state_ = state;
  if (state != ViewerState::kSearching && state != ViewerState::kAsking &&
      state != ViewerState::kLive) {
    weak_factory_.InvalidateWeakPtrs();
    timeout_.Stop();
    search_.reset();
    link_.reset();
  }
  on_state_.Run(state);  // May destroy `this`.
}

}  // namespace ahoi::live_preview
