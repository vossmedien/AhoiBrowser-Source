// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/source_session.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"

namespace ahoi::live_preview {
namespace {

constexpr base::TimeDelta kRequestTimeout = base::Seconds(10);
constexpr base::TimeDelta kAnswerTimeout = base::Minutes(2);
constexpr base::TimeDelta kGoodbyeTimeout = base::Seconds(2);
constexpr base::TimeDelta kRecheckInterval = base::Seconds(1);

}  // namespace

SourceSession::SourceSession(std::unique_ptr<Link> link,
                             SourceHost& host,
                             DoneCallback on_done)
    : link_(std::move(link)), host_(host), on_done_(std::move(on_done)) {}

SourceSession::~SourceSession() = default;

void SourceSession::Start() {
  timeout_.Start(
      FROM_HERE, kRequestTimeout,
      base::BindOnce(&SourceSession::Finish, base::Unretained(this)));
  link_->Start(
      base::BindRepeating(&SourceSession::OnMessage,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&SourceSession::Finish, weak_factory_.GetWeakPtr()));
}

void SourceSession::Recheck() {
  if (!active() || StillAllowed()) {
    return;
  }
  End(host_->LocalDocument(request_.page_id) == document_
          ? LinkState::kStopped
          : LinkState::kPageGone);
}

void SourceSession::Stop() {
  if (active()) {
    End(LinkState::kStopped);
  } else if (phase_ == Phase::kWaiting) {
    Finish();
  }
}

void SourceSession::OnMessage(Message message) {
  switch (phase_) {
    case Phase::kWaiting:
      OnRequest(message);
      return;
    case Phase::kLive:
      if (message.type == MessageType::kFrameShown && picture_under_way_) {
        picture_under_way_ = false;
        feed_->OnPictureShown();
        return;
      }
      break;
    case Phase::kEnding:
    case Phase::kDone:
      // An answer to the last picture may cross the end.
      return;
    case Phase::kAsking:
      break;
  }
  Finish();
}

void SourceSession::OnRequest(const Message& message) {
  const std::optional<Request> request = message.type == MessageType::kRequest
                                             ? DecodeRequest(message.payload)
                                             : std::nullopt;
  const std::optional<std::u16string> name =
      request ? host_->OwnDeviceName(request->viewer_device_id) : std::nullopt;
  if (!name) {
    Finish();
    return;
  }
  request_ = *request;
  device_name_ = *name;
  if (host_->IsScreenLocked() || host_->IsRefusing()) {
    End(LinkState::kDenied);
    return;
  }
  document_ = host_->LocalDocument(request_.page_id);
  if (!document_) {
    End(LinkState::kPageGone);
    return;
  }
  if (!host_->MayAsk()) {
    End(LinkState::kBusy);
    return;
  }
  phase_ = Phase::kAsking;
  link_->Send(EncodeState(LinkState::kAsking));
  timeout_.Start(
      FROM_HERE, kAnswerTimeout,
      base::BindOnce(&SourceSession::OnAnswer, base::Unretained(this), false));
  recheck_.Start(
      FROM_HERE, kRecheckInterval,
      base::BindRepeating(&SourceSession::Recheck, base::Unretained(this)));
  question_ = host_->Ask(
      request_.page_id, device_name_,
      base::BindOnce(&SourceSession::OnAnswer, weak_factory_.GetWeakPtr()));
}

void SourceSession::OnAnswer(bool accepted) {
  if (phase_ != Phase::kAsking) {
    return;
  }
  if (!accepted) {
    host_->OnDeclined();
    End(LinkState::kDenied);
    return;
  }
  // The page or the device can have changed while the question was open.
  if (!StillAllowed()) {
    Recheck();
    return;
  }
  question_.reset();
  timeout_.Stop();
  phase_ = Phase::kLive;
  link_->Send(EncodeState(LinkState::kLive));
  notice_ = host_->ShowNotice(
      request_.page_id, device_name_,
      base::BindOnce(&SourceSession::Stop, weak_factory_.GetWeakPtr()));
  feed_ = host_->Capture(
      request_.page_id,
      base::BindRepeating(&SourceSession::OnPicture,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&SourceSession::End, weak_factory_.GetWeakPtr(),
                     LinkState::kPageGone));
  // Without the notice the user could not see or stop the preview.
  if (!notice_ || !feed_) {
    End(LinkState::kPageGone);
  }
}

void SourceSession::OnPicture(std::vector<uint8_t> jpeg) {
  if (phase_ != Phase::kLive || picture_under_way_) {
    return;
  }
  if (!StillAllowed()) {
    Recheck();
    return;
  }
  picture_under_way_ = true;
  link_->Send(EncodeMessage(MessageType::kFrame, jpeg));
}

bool SourceSession::StillAllowed() const {
  return host_->OwnDeviceName(request_.viewer_device_id) &&
         !host_->IsScreenLocked() && document_ &&
         host_->LocalDocument(request_.page_id) == document_;
}

void SourceSession::End(LinkState reason) {
  if (phase_ == Phase::kEnding || phase_ == Phase::kDone) {
    return;
  }
  phase_ = Phase::kEnding;
  recheck_.Stop();
  question_.reset();
  notice_.reset();
  feed_.reset();
  link_->Send(EncodeState(reason));
  timeout_.Start(
      FROM_HERE, kGoodbyeTimeout,
      base::BindOnce(&SourceSession::Finish, base::Unretained(this)));
}

void SourceSession::Finish() {
  if (phase_ == Phase::kDone) {
    return;
  }
  phase_ = Phase::kDone;
  timeout_.Stop();
  recheck_.Stop();
  question_.reset();
  notice_.reset();
  feed_.reset();
  std::move(on_done_).Run(this);  // May destroy `this`.
}

}  // namespace ahoi::live_preview
