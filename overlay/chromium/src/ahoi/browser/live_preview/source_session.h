// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_SOURCE_SESSION_H_
#define AHOI_BROWSER_LIVE_PREVIEW_SOURCE_SESSION_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_link.h"
#include "ahoi/browser/live_preview/live_preview_protocol.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/uuid.h"

namespace ahoi::live_preview {

// Something visible or running that ends when it is destroyed, without calling
// back.
class Holder {
 public:
  virtual ~Holder() = default;
};

// Pictures of one tab.
class PictureFeed : public Holder {
 public:
  virtual void OnPictureShown() = 0;
};

// What showing a tab needs from the browser.
class SourceHost {
 public:
  using PictureCallback = base::RepeatingCallback<void(std::vector<uint8_t>)>;

  virtual ~SourceHost() = default;
  // The name of another device of the user, or nothing when it is unknown or
  // its access was revoked.
  virtual std::optional<std::u16string> OwnDeviceName(
      const base::Uuid& device_id) = 0;
  // The open local file of the page in a regular window, or nothing. Only
  // compared with itself, never sent.
  virtual std::optional<std::string> LocalDocument(
      const base::Uuid& page_id) = 0;
  // False while another request is being asked or shown.
  virtual bool MayAsk() = 0;
  // The user declined; further requests are refused for a while.
  virtual void OnDeclined() = 0;
  virtual bool IsRefusing() = 0;
  virtual bool IsScreenLocked() = 0;
  // `answer` runs once, never before this returns.
  virtual std::unique_ptr<Holder> Ask(
      const base::Uuid& page_id,
      const std::u16string& device_name,
      base::OnceCallback<void(bool)> answer) = 0;
  virtual std::unique_ptr<Holder> ShowNotice(const base::Uuid& page_id,
                                             const std::u16string& device_name,
                                             base::OnceClosure on_stop) = 0;
  // Neither callback runs before this returns.
  virtual std::unique_ptr<PictureFeed> Capture(const base::Uuid& page_id,
                                               PictureCallback on_picture,
                                               base::OnceClosure on_ended) = 0;
};

// One request to see a tab of this Mac: check, ask, show until either side or
// the tab ends it. Nothing is sent before the user agreed.
class SourceSession {
 public:
  using DoneCallback = base::OnceCallback<void(SourceSession*)>;

  // `on_done` runs once and may destroy the session.
  SourceSession(std::unique_ptr<Link> link,
                SourceHost& host,
                DoneCallback on_done);
  SourceSession(const SourceSession&) = delete;
  SourceSession& operator=(const SourceSession&) = delete;
  ~SourceSession();

  void Start();
  // The user is being asked or the tab is being shown.
  bool active() const {
    return phase_ == Phase::kAsking || phase_ == Phase::kLive;
  }
  // Devices, the lock state or the page may have changed.
  void Recheck();
  void Stop();

 private:
  enum class Phase { kWaiting, kAsking, kLive, kEnding, kDone };

  void OnMessage(Message message);
  void OnRequest(const Message& message);
  void OnAnswer(bool accepted);
  void OnPicture(std::vector<uint8_t> jpeg);
  bool StillAllowed() const;
  // Tells the viewer why, then waits shortly so that the message arrives.
  void End(LinkState reason);
  void Finish();

  std::unique_ptr<Link> link_;
  const raw_ref<SourceHost> host_;
  DoneCallback on_done_;
  Phase phase_ = Phase::kWaiting;
  Request request_;
  std::u16string device_name_;
  // What the user was asked about. Another file needs another question.
  std::optional<std::string> document_;
  bool picture_under_way_ = false;
  std::unique_ptr<Holder> question_;
  std::unique_ptr<Holder> notice_;
  std::unique_ptr<PictureFeed> feed_;
  base::OneShotTimer timeout_;
  base::RepeatingTimer recheck_;
  base::WeakPtrFactory<SourceSession> weak_factory_{this};
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_SOURCE_SESSION_H_
