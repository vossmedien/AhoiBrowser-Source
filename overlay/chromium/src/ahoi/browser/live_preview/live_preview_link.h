// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_LINK_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_LINK_H_

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_protocol.h"
#include "base/functional/callback.h"

namespace ahoi::live_preview {

// One encrypted connection between two of the user's devices in the same
// network. Runs on the main thread; destroying it closes the connection and
// guarantees that no callback follows.
class Link {
 public:
  using MessageCallback = base::RepeatingCallback<void(Message)>;

  virtual ~Link() = default;
  // `on_closed` runs at most once, also when the other side fails the
  // handshake. Either callback may destroy the link.
  virtual void Start(MessageCallback on_message,
                     base::OnceClosure on_closed) = 0;
  virtual void Send(std::vector<uint8_t> message) = 0;
};

// Announces this device under `service_name` while it exists.
class LinkListener {
 public:
  virtual ~LinkListener() = default;
};

using NewLinkCallback = base::RepeatingCallback<void(std::unique_ptr<Link>)>;
std::unique_ptr<LinkListener> ListenForLinks(const LinkKey& key,
                                             std::string service_name,
                                             NewLinkCallback on_link);

// Looks for a device whose service name `matches` and calls `on_found` once
// with a link that still has to be started. Destroying it ends the search.
class LinkSearch {
 public:
  virtual ~LinkSearch() = default;
};

std::unique_ptr<LinkSearch> SearchForLink(
    const LinkKey& key,
    base::RepeatingCallback<bool(std::string_view)> matches,
    base::OnceCallback<void(std::unique_ptr<Link>)> on_found);

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_LINK_H_
