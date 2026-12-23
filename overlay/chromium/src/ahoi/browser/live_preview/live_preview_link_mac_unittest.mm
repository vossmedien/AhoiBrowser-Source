// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_link.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::live_preview {
namespace {

LinkKey Key(uint8_t value) {
  LinkKey key;
  key.fill(value);
  return key;
}

// Real Bonjour and TLS on this Mac, as between two Macs in one network.
TEST(LivePreviewLinkMacTest, OnlyTheSameKeyConnects) {
  base::test::TaskEnvironment environment(
      base::test::TaskEnvironment::MainThreadType::UI);
  const base::Uuid device = base::Uuid::GenerateRandomV4();
  const std::string name = ServiceName(Key(1), device, base::Time::Now());
  const auto matches = base::BindRepeating(
      [](const std::string& expected, std::string_view found) {
        return found == expected;
      },
      name);
  const Request request{.page_id = base::Uuid::GenerateRandomV4(),
                        .viewer_device_id = base::Uuid::GenerateRandomV4()};

  std::optional<Request> received;
  std::unique_ptr<Link> source;
  base::RunLoop connected;
  std::unique_ptr<LinkListener> listener = ListenForLinks(
      Key(1), name, base::BindLambdaForTesting([&](std::unique_ptr<Link> link) {
        source = std::move(link);
        source->Start(base::BindLambdaForTesting([&](Message message) {
                        received = DecodeRequest(message.payload);
                        connected.Quit();
                      }),
                      base::DoNothing());
      }));

  const auto ask = [&](uint8_t key, base::OnceClosure on_closed) {
    std::pair<std::unique_ptr<LinkSearch>,
              std::shared_ptr<std::unique_ptr<Link>>>
        result;
    result.second = std::make_shared<std::unique_ptr<Link>>();
    result.first = SearchForLink(
        Key(key), matches,
        base::BindOnce(
            [](std::shared_ptr<std::unique_ptr<Link>> out, Request request,
               base::OnceClosure on_closed, std::unique_ptr<Link> link) {
              *out = std::move(link);
              (*out)->Start(base::DoNothing(), std::move(on_closed));
              (*out)->Send(EncodeRequest(request));
            },
            result.second, request, std::move(on_closed)));
    return result;
  };

  {
    auto wrong = ask(2, base::DoNothing());
    base::RunLoop wait;
    base::OneShotTimer timer;
    timer.Start(FROM_HERE, base::Seconds(2), wait.QuitClosure());
    wait.Run();
    EXPECT_FALSE(received);
    // Not even a connection is handed on.
    EXPECT_FALSE(source);
  }
  auto right = ask(1, base::DoNothing());
  connected.Run();
  EXPECT_EQ(request, received);
}

}  // namespace
}  // namespace ahoi::live_preview
