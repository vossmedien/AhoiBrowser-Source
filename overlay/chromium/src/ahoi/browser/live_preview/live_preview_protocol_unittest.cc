// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_protocol.h"

#include "base/containers/extend.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::live_preview {
namespace {

LinkKey Key(uint8_t value) {
  LinkKey key;
  key.fill(value);
  return key;
}

TEST(LivePreviewProtocolTest, RequestAndStateSurviveTheWire) {
  const Request request{.page_id = base::Uuid::GenerateRandomV4(),
                        .viewer_device_id = base::Uuid::GenerateRandomV4()};
  std::vector<uint8_t> stream = EncodeRequest(request);
  base::Extend(stream, EncodeState(LinkState::kLive));

  // One byte at a time, as a slow network would deliver it.
  MessageReader reader;
  std::vector<Message> messages;
  for (uint8_t byte : stream) {
    ASSERT_TRUE(reader.Append(base::span_from_ref(byte)));
    while (std::optional<Message> message = reader.Next()) {
      messages.push_back(std::move(*message));
    }
  }
  ASSERT_EQ(2u, messages.size());
  EXPECT_EQ(request, DecodeRequest(messages[0].payload));
  EXPECT_EQ(LinkState::kLive, DecodeState(messages[1].payload));
}

TEST(LivePreviewProtocolTest, RejectsMalformedInput) {
  EXPECT_FALSE(DecodeRequest({}));
  EXPECT_FALSE(DecodeRequest(std::vector<uint8_t>(73, 'x')));
  EXPECT_FALSE(DecodeState({}));
  EXPECT_FALSE(DecodeState(std::vector<uint8_t>{0}));
  EXPECT_FALSE(DecodeState(std::vector<uint8_t>{200}));

  // A length far beyond a picture breaks the stream for good.
  MessageReader reader;
  const std::vector<uint8_t> huge(16, 0xff);
  const bool accepted = reader.Append(huge);
  EXPECT_FALSE(reader.Next());
  EXPECT_FALSE(accepted && reader.Append(huge));
}

TEST(LivePreviewProtocolTest, SourceAcceptsNoPictures) {
  const std::vector<uint8_t> picture =
      EncodeMessage(MessageType::kFrame, std::vector<uint8_t>{1});
  MessageReader viewer;
  EXPECT_TRUE(viewer.Append(picture));
  EXPECT_TRUE(viewer.Next());
  MessageReader source(MessageReader::Accepts::kControlOnly);
  EXPECT_FALSE(source.Append(picture));
}

TEST(LivePreviewProtocolTest, ServiceNameChangesDailyAndHidesTheDevice) {
  const base::Uuid device = base::Uuid::GenerateRandomV4();
  const base::Time now = base::Time::UnixEpoch() + base::Days(20000.5);
  const std::string name = ServiceName(Key(1), device, now);
  EXPECT_EQ(std::string::npos, name.find(device.AsLowercaseString()));
  EXPECT_NE(name, ServiceName(Key(1), device, now + base::Days(1)));
  EXPECT_NE(name, ServiceName(Key(2), device, now));
  EXPECT_TRUE(IsServiceNameOf(name, Key(1), device, now));
  // The other Mac may be a day ahead or behind around midnight, not more.
  EXPECT_TRUE(IsServiceNameOf(name, Key(1), device, now + base::Days(1)));
  EXPECT_FALSE(IsServiceNameOf(name, Key(1), device, now + base::Days(3)));
  EXPECT_FALSE(IsServiceNameOf(name, Key(2), device, now));
  EXPECT_FALSE(
      IsServiceNameOf(name, Key(1), base::Uuid::GenerateRandomV4(), now));
}

}  // namespace
}  // namespace ahoi::live_preview
