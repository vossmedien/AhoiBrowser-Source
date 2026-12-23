// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PROTOCOL_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PROTOCOL_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace ahoi::live_preview {

// Shared by the user's own devices, derived from the sync key and never sent.
using LinkKey = std::array<uint8_t, 32>;

inline constexpr char kServiceType[] = "_ahoi-tab._tcp";

// Picture only. There is no message for input, sound, an address or a file.
enum class MessageType : uint8_t {
  kRequest = 1,     // Viewer: page and device ids.
  kState = 2,       // Source: one LinkState byte.
  kFrame = 3,       // Source: one JPEG picture.
  kFrameShown = 4,  // Viewer: the next picture may follow.
};

enum class LinkState : uint8_t {
  kAsking = 1,
  kLive = 2,
  kDenied = 3,
  kPageGone = 4,
  kStopped = 5,
  kBusy = 6,
};

struct Message {
  MessageType type = MessageType::kRequest;
  std::vector<uint8_t> payload;

  friend bool operator==(const Message&, const Message&) = default;
};

struct Request {
  base::Uuid page_id;
  base::Uuid viewer_device_id;

  friend bool operator==(const Request&, const Request&) = default;
};

std::vector<uint8_t> EncodeMessage(MessageType type,
                                   base::span<const uint8_t> payload);
std::vector<uint8_t> EncodeRequest(const Request& request);
std::optional<Request> DecodeRequest(base::span<const uint8_t> payload);
std::vector<uint8_t> EncodeState(LinkState state);
std::optional<LinkState> DecodeState(base::span<const uint8_t> payload);

// Splits the byte stream into messages. A malformed or oversized message
// breaks the reader for good, so the connection must be closed.
class MessageReader {
 public:
  enum class Accepts { kEverything, kControlOnly };

  explicit MessageReader(Accepts accepts = Accepts::kEverything);
  MessageReader(const MessageReader&) = delete;
  MessageReader& operator=(const MessageReader&) = delete;
  ~MessageReader();

  // Returns false once the stream is broken.
  [[nodiscard]] bool Append(base::span<const uint8_t> bytes);
  std::optional<Message> Next();

 private:
  std::optional<size_t> MaxPayload(uint8_t type) const;

  const Accepts accepts_;
  std::vector<uint8_t> buffer_;
  bool broken_ = false;
};

// The network name of a device on one day. Only the user's own devices can
// compute it, and it changes daily, so it identifies nobody in other networks.
std::string ServiceName(const LinkKey& key,
                        const base::Uuid& device_id,
                        base::Time now);
// Clocks may differ around midnight.
bool IsServiceNameOf(std::string_view name,
                     const LinkKey& key,
                     const base::Uuid& device_id,
                     base::Time now);

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PROTOCOL_H_
