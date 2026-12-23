// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_protocol.h"

#include "base/containers/to_vector.h"
#include "base/numerics/byte_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "crypto/hmac.h"

namespace ahoi::live_preview {
namespace {

constexpr size_t kHeaderSize = 5;  // Big-endian length, then the type.
constexpr size_t kMaxControlSize = 256;
constexpr size_t kMaxFrameSize = 8 * 1024 * 1024;
constexpr size_t kUuidLength = 36;
constexpr uint8_t kProtocolVersion = 1;

}  // namespace

std::vector<uint8_t> EncodeMessage(MessageType type,
                                   base::span<const uint8_t> payload) {
  std::vector<uint8_t> result = base::ToVector(
      base::U32ToBigEndian(static_cast<uint32_t>(payload.size())));
  result.reserve(kHeaderSize + payload.size());
  result.push_back(static_cast<uint8_t>(type));
  result.insert(result.end(), payload.begin(), payload.end());
  return result;
}

std::vector<uint8_t> EncodeRequest(const Request& request) {
  std::string payload(1, static_cast<char>(kProtocolVersion));
  base::StrAppend(&payload, {request.page_id.AsLowercaseString(),
                             request.viewer_device_id.AsLowercaseString()});
  return EncodeMessage(MessageType::kRequest, base::as_byte_span(payload));
}

std::optional<Request> DecodeRequest(base::span<const uint8_t> payload) {
  if (payload.size() != 1 + 2 * kUuidLength ||
      payload.front() != kProtocolVersion) {
    return std::nullopt;
  }
  const std::string_view text = base::as_string_view(payload.subspan(1u));
  Request request{
      .page_id = base::Uuid::ParseLowercase(text.substr(0, kUuidLength)),
      .viewer_device_id = base::Uuid::ParseLowercase(text.substr(kUuidLength))};
  if (!request.page_id.is_valid() || !request.viewer_device_id.is_valid()) {
    return std::nullopt;
  }
  return request;
}

std::vector<uint8_t> EncodeState(LinkState state) {
  const uint8_t value = static_cast<uint8_t>(state);
  return EncodeMessage(MessageType::kState, base::span_from_ref(value));
}

std::optional<LinkState> DecodeState(base::span<const uint8_t> payload) {
  if (payload.size() != 1 ||
      payload.front() < static_cast<uint8_t>(LinkState::kAsking) ||
      payload.front() > static_cast<uint8_t>(LinkState::kBusy)) {
    return std::nullopt;
  }
  return static_cast<LinkState>(payload.front());
}

MessageReader::MessageReader(Accepts accepts) : accepts_(accepts) {}
MessageReader::~MessageReader() = default;

bool MessageReader::Append(base::span<const uint8_t> bytes) {
  if (broken_) {
    return false;
  }
  buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
  if (buffer_.size() >= kHeaderSize) {
    const auto header = base::span(buffer_).first<kHeaderSize>();
    const auto limit = MaxPayload(header[4]);
    broken_ = !limit || base::U32FromBigEndian(header.first<4u>()) > *limit;
  }
  return !broken_;
}

std::optional<size_t> MessageReader::MaxPayload(uint8_t type) const {
  switch (static_cast<MessageType>(type)) {
    case MessageType::kRequest:
    case MessageType::kState:
    case MessageType::kFrameShown:
      return kMaxControlSize;
    case MessageType::kFrame:
      if (accepts_ == Accepts::kEverything) {
        return kMaxFrameSize;
      }
      break;
  }
  return std::nullopt;
}

std::optional<Message> MessageReader::Next() {
  if (broken_ || buffer_.size() < kHeaderSize) {
    return std::nullopt;
  }
  const auto bytes = base::span(buffer_);
  const auto limit = MaxPayload(bytes[4]);
  const size_t size = base::U32FromBigEndian(bytes.first<4u>());
  if (!limit || size > *limit) {
    broken_ = true;
    return std::nullopt;
  }
  if (bytes.size() < kHeaderSize + size) {
    return std::nullopt;
  }
  Message message{.type = static_cast<MessageType>(bytes[4]),
                  .payload = base::ToVector(bytes.subspan(kHeaderSize, size))};
  buffer_.erase(buffer_.begin(), buffer_.begin() + kHeaderSize + size);
  return message;
}

std::string ServiceName(const LinkKey& key,
                        const base::Uuid& device_id,
                        base::Time now) {
  const int64_t day = now.ToDeltaSinceWindowsEpoch().InDays();
  const std::string subject =
      base::StrCat({"service:", device_id.AsLowercaseString(), ":",
                    base::NumberToString(day)});
  const auto mac = crypto::hmac::SignSha256(key, base::as_byte_span(subject));
  return base::ToLowerASCII(base::HexEncode(base::span(mac).first<12u>()));
}

bool IsServiceNameOf(std::string_view name,
                     const LinkKey& key,
                     const base::Uuid& device_id,
                     base::Time now) {
  for (const int day : {0, -1, 1}) {
    if (name == ServiceName(key, device_id, now + base::Days(day))) {
      return true;
    }
  }
  return false;
}

}  // namespace ahoi::live_preview
