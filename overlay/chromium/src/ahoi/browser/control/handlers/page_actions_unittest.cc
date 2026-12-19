// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_actions.h"
#include "ahoi/browser/control/handlers/page_screenshot_resize.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/control/handlers/page_frames.h"
#include "ahoi/browser/control/handlers/page_input_actions.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/web_contents_tester.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

constexpr size_t kMaxExpressionBytes = 1024 * 1024;
constexpr size_t kMaxWaitPatternBytes = 2048;

// A PNG signature followed by an IHDR chunk header and the given dimensions.
std::vector<uint8_t> PngHeader(uint32_t width, uint32_t height) {
  std::vector<uint8_t> bytes = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
                                0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52};
  const auto append = [&bytes](uint32_t value) {
    bytes.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<uint8_t>(value & 0xFF));
  };
  append(width);
  append(height);
  return bytes;
}

using PageAction = void (*)(content::WebContents*,
                            const ControlParams&,
                            DeferredCompletion);

ControlResult Call(PageAction action,
                   content::WebContents* contents,
                   const ControlParams& params) {
  base::test::TestFuture<ControlResult> future;
  action(contents, params, future.GetCallback());
  return future.Take();
}

void ExpectError(const ControlResult& result, const char* expected_code) {
  EXPECT_FALSE(result.ok) << "expected an error, got a success";
  EXPECT_EQ(result.error_code, expected_code) << result.error_message;
  EXPECT_FALSE(result.error_message.empty());
}

class PageActionsTest : public testing::Test {
 protected:
  // A tab that never navigated: its committed URL is empty, so every handler
  // rejects it before it could attach to a page target.
  content::WebContents* blank_contents() { return blank_.get(); }

  // A tab with an http(s) document, i.e. a page the handlers may inspect.
  content::WebContents* web_contents() { return web_.get(); }

  void SetUp() override {
    blank_ =
        content::WebContentsTester::CreateTestWebContents(&profile_, nullptr);
    web_ =
        content::WebContentsTester::CreateTestWebContents(&profile_, nullptr);
    content::WebContentsTester::For(web_.get())
        ->NavigateAndCommit(GURL("https://example.test/docs"));
  }

  void TearDown() override {
    web_.reset();
    blank_.reset();
  }

 private:
  content::BrowserTaskEnvironment environment_;
  content::RenderViewHostTestEnabler renderer_;
  TestingProfile profile_;
  std::unique_ptr<content::WebContents> blank_;
  std::unique_ptr<content::WebContents> web_;
};

TEST_F(PageActionsTest, MissingPageIsNotFound) {
  const ControlParams params;
  ExpectError(Call(Evaluate, nullptr, params), "not_found");
  ExpectError(Call(Screenshot, nullptr, params), "not_found");
  ExpectError(Call(Content, nullptr, params), "not_found");
  ExpectError(Call(WaitFor, nullptr, params), "not_found");
}

TEST_F(PageActionsTest, EvaluateRejectsInvalidParams) {
  content::WebContents* contents = blank_contents();

  ExpectError(Call(Evaluate, contents, ControlParams()), "invalid_params");

  ControlParams empty_expression;
  empty_expression.Set("expression", "");
  ExpectError(Call(Evaluate, contents, empty_expression), "invalid_params");

  ControlParams wrong_type;
  wrong_type.Set("expression", 7);
  ExpectError(Call(Evaluate, contents, wrong_type), "invalid_params");

  ControlParams too_long;
  too_long.Set("expression", std::string(kMaxExpressionBytes + 1, 'a'));
  ExpectError(Call(Evaluate, contents, too_long), "invalid_params");

  ControlParams bad_await;
  bad_await.Set("expression", "1 + 1");
  bad_await.Set("awaitPromise", "yes");
  ExpectError(Call(Evaluate, contents, bad_await), "invalid_params");
}

TEST_F(PageActionsTest, ScreenshotRejectsInvalidParams) {
  content::WebContents* contents = blank_contents();

  ControlParams bad_full_page;
  bad_full_page.Set("fullPage", 1);
  ExpectError(Call(Screenshot, contents, bad_full_page), "invalid_params");

  ControlParams jpeg;
  jpeg.Set("format", "jpeg");
  ExpectError(Call(Screenshot, contents, jpeg), "invalid_params");

  ControlParams numeric_format;
  numeric_format.Set("format", 3);
  ExpectError(Call(Screenshot, contents, numeric_format), "invalid_params");
}

TEST_F(PageActionsTest, ContentRejectsInvalidFormat) {
  content::WebContents* contents = blank_contents();

  ControlParams accessibility;
  accessibility.Set("format", "accessibility");
  ExpectError(Call(Content, contents, accessibility), "invalid_params");

  ControlParams numeric_format;
  numeric_format.Set("format", 1);
  ExpectError(Call(Content, contents, numeric_format), "invalid_params");
}

TEST_F(PageActionsTest, WaitForRejectsInvalidParams) {
  content::WebContents* contents = blank_contents();

  ExpectError(Call(WaitFor, contents, ControlParams()), "invalid_params");

  ControlParams two_modes;
  two_modes.Set("selector", "#main");
  two_modes.Set("text", "ready");
  ExpectError(Call(WaitFor, contents, two_modes), "invalid_params");

  ControlParams empty_selector;
  empty_selector.Set("selector", "");
  ExpectError(Call(WaitFor, contents, empty_selector), "invalid_params");

  ControlParams numeric_selector;
  numeric_selector.Set("selector", 42);
  ExpectError(Call(WaitFor, contents, numeric_selector), "invalid_params");

  ControlParams long_pattern;
  long_pattern.Set("urlPattern", std::string(kMaxWaitPatternBytes + 1, '*'));
  ExpectError(Call(WaitFor, contents, long_pattern), "invalid_params");

  ControlParams negative_timeout;
  negative_timeout.Set("selector", "#main");
  negative_timeout.Set("timeoutMs", -1);
  ExpectError(Call(WaitFor, contents, negative_timeout), "invalid_params");

  ControlParams huge_timeout;
  huge_timeout.Set("selector", "#main");
  huge_timeout.Set("timeoutMs", 60001);
  ExpectError(Call(WaitFor, contents, huge_timeout), "invalid_params");

  ControlParams string_timeout;
  string_timeout.Set("selector", "#main");
  string_timeout.Set("timeoutMs", "soon");
  ExpectError(Call(WaitFor, contents, string_timeout), "invalid_params");
}

TEST_F(PageActionsTest, NonHttpPageIsUnsupported) {
  content::WebContents* contents = blank_contents();

  ControlParams expression;
  expression.Set("expression", "document.title");
  ExpectError(Call(Evaluate, contents, expression), "unsupported");
  ExpectError(Call(Screenshot, contents, ControlParams()), "unsupported");
  ExpectError(Call(Content, contents, ControlParams()), "unsupported");

  ControlParams wait;
  wait.Set("selector", "#main");
  ExpectError(Call(WaitFor, contents, wait), "unsupported");
}

// #83 K2: the page tools that take a `frameId` (page.snapshot, page.content,
// page.evaluate) all pass CheckFrameAccess first. A frame of another origin is
// refused without page_script, even when it runs in the tab's process; a frame
// of the tab's own origin is not.
TEST_F(PageActionsTest, AForeignFrameNeedsPageScript) {
  content::WebContents* contents = web_contents();
  content::WebContentsTester::For(contents)->NavigateAndCommit(
      GURL("https://shop.example.com/cart"));
  content::RenderFrameHost* main = contents->GetPrimaryMainFrame();
  // Same site, other origin: origin-keyed processes are off by default, so
  // the frame stays in the tab's process and only the origin rule stops it.
  content::RenderFrameHost* foreign =
      content::NavigationSimulator::NavigateAndCommitFromDocument(
          GURL("https://pay.example.com/card?session=1"),
          content::RenderFrameHostTester::For(main)->AppendChild("pay"));
  content::RenderFrameHost* own =
      content::NavigationSimulator::NavigateAndCommitFromDocument(
          GURL("https://shop.example.com/help"),
          content::RenderFrameHostTester::For(main)->AppendChild("help"));
  ASSERT_TRUE(foreign);
  ASSERT_TRUE(own);
  ASSERT_FALSE(foreign->IsCrossProcessSubframe());

  const ScopeSet reader = {Scope::kReadContent};
  const ScopeSet scripter = {Scope::kReadContent, Scope::kPageScript};
  ControlParams foreign_frame;
  foreign_frame.Set("frameId", foreign->GetDevToolsFrameToken().ToString());
  ControlParams own_frame;
  own_frame.Set("frameId", own->GetDevToolsFrameToken().ToString());

  std::optional<ControlResult> denied =
      CheckFrameAccess(contents, foreign_frame, reader);
  ASSERT_TRUE(denied);
  EXPECT_EQ(denied->error_code, "scope_denied");
  EXPECT_FALSE(CheckFrameAccess(contents, foreign_frame, scripter));
  EXPECT_FALSE(CheckFrameAccess(contents, own_frame, reader));
  EXPECT_FALSE(CheckFrameAccess(contents, ControlParams(), reader));

  // An unknown frame is not_found, never a silent fallback to the top frame.
  ControlParams unknown;
  unknown.Set("frameId", "0123456789ABCDEF0123456789ABCDEF");
  std::optional<ControlResult> missing =
      CheckFrameAccess(contents, unknown, scripter);
  ASSERT_TRUE(missing);
  EXPECT_EQ(missing->error_code, "not_found");

  // page.frames shows the foreign frame without its query to a reader.
  const ControlResult listed = ListFrames(contents, ControlParams(), reader);
  ASSERT_TRUE(listed.ok);
  bool saw_foreign = false;
  for (const base::Value& entry : *listed.value.FindList("frames")) {
    const base::DictValue& frame = entry.GetDict();
    if (*frame.FindString("origin") == "https://pay.example.com") {
      saw_foreign = true;
      EXPECT_EQ(frame.FindBool("sameOrigin"), false);
      EXPECT_EQ(*frame.FindString("url"), "https://pay.example.com/card");
    }
  }
  EXPECT_TRUE(saw_foreign);
}

TEST_F(PageActionsTest, ReadPngSizeReadsHeader) {
  const std::vector<uint8_t> header = PngHeader(640, 480);
  std::optional<PageScreenshotSize> size = ReadPngSize(header);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size->width, 640);
  EXPECT_EQ(size->height, 480);

  const std::vector<uint8_t> tall_header = PngHeader(1280, 9000);
  std::optional<PageScreenshotSize> tall = ReadPngSize(tall_header);
  ASSERT_TRUE(tall.has_value());
  EXPECT_EQ(tall->width, 1280);
  EXPECT_EQ(tall->height, 9000);
}

TEST_F(PageActionsTest, ReadPngSizeRejectsForeignAndTruncatedData) {
  const std::vector<uint8_t> empty;
  EXPECT_FALSE(ReadPngSize(empty).has_value());

  std::vector<uint8_t> truncated = PngHeader(10, 10);
  truncated.resize(23);
  EXPECT_FALSE(ReadPngSize(truncated).has_value());

  std::vector<uint8_t> jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46,
                               0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01,
                               0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  EXPECT_FALSE(ReadPngSize(jpeg).has_value());

  std::vector<uint8_t> wrong_chunk = PngHeader(10, 10);
  wrong_chunk[12] = 'I';
  wrong_chunk[13] = 'D';
  wrong_chunk[14] = 'A';
  wrong_chunk[15] = 'T';
  EXPECT_FALSE(ReadPngSize(wrong_chunk).has_value());

  const std::vector<uint8_t> zero_width = PngHeader(0, 10);
  EXPECT_FALSE(ReadPngSize(zero_width).has_value());

  const std::vector<uint8_t> zero_height = PngHeader(10, 0);
  EXPECT_FALSE(ReadPngSize(zero_height).has_value());
}

// AC-33: an unmatched page yields `{matched:false}` within the requested budget
// instead of blocking the caller. A test renderer never answers DevTools
// commands, which is the worst case for the timeout path; a browser test covers
// the matching path.
TEST_F(PageActionsTest, WaitForOnLivePageReturnsWithoutHanging) {
  ControlParams params;
  params.Set("selector", "#never-present");
  params.Set("timeoutMs", 50);

  const base::TimeTicks start = base::TimeTicks::Now();
  const ControlResult result = Call(WaitFor, web_contents(), params);
  const base::TimeDelta elapsed = base::TimeTicks::Now() - start;
  EXPECT_LT(elapsed, base::Seconds(5));

  if (result.ok) {
    const std::optional<bool> matched = result.value.FindBool("matched");
    ASSERT_TRUE(matched.has_value());
    EXPECT_FALSE(*matched);
    // The answer ran from inside the session; it detaches right after.
    base::RunLoop().RunUntilIdle();
    EXPECT_FALSE(content::DevToolsAgentHost::GetOrCreateFor(web_contents())
                     ->IsAttached());
    return;
  }
  // Without a live renderer the page target may refuse the control session.
  EXPECT_TRUE(result.error_code == "unsupported" ||
              result.error_code == "not_found" ||
              result.error_code == "job_failed")
      << result.error_code << ": " << result.error_message;
}

// Stands for the DevTools session the probe owns in production.
class ProbeOwner {
 public:
  explicit ProbeOwner(bool* destroyed) : destroyed_(destroyed) {}
  ~ProbeOwner() { *destroyed_ = true; }

 private:
  raw_ptr<bool> destroyed_;
};

PageSession::Outcome ProbeAnswer(bool matched) {
  base::DictValue remote;
  remote.Set("value", matched);
  PageSession::Outcome outcome;
  outcome.status = PageSession::Status::kOk;
  outcome.value.Set("result", std::move(remote));
  return outcome;
}

class WaitLoopTest : public testing::Test {
 protected:
  struct Run {
    int matching_probe = 0;
    base::TimeDelta answer_after;
    int probes = 0;
    int running = 0;
    int most_running = 0;
  };

  static void Probe(Run* run,
                    ProbeOwner*,
                    base::TimeDelta,
                    base::OnceCallback<void(PageSession::Outcome)> answer) {
    ++run->probes;
    ++run->running;
    run->most_running = std::max(run->most_running, run->running);
    const bool matched =
        run->matching_probe > 0 && run->probes >= run->matching_probe;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](Run* run, bool matched,
               base::OnceCallback<void(PageSession::Outcome)> answer) {
              --run->running;
              std::move(answer).Run(ProbeAnswer(matched));
            },
            run, matched, std::move(answer)),
        run->answer_after);
  }

  ControlResult Wait(Run* run, base::TimeDelta timeout, bool* destroyed) {
    base::test::TestFuture<ControlResult> result;
    RunWaitLoop(base::BindRepeating(
                    &WaitLoopTest::Probe, run,
                    base::Owned(std::make_unique<ProbeOwner>(destroyed))),
                base::TimeTicks::Now() + timeout, result.GetCallback());
    environment_.FastForwardBy(timeout + base::Seconds(1));
    return result.Take();
  }

  base::test::TaskEnvironment environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
};

TEST_F(WaitLoopTest, ReleasesTheSessionAfterMoreThanOneProbe) {
  Run run{.matching_probe = 2, .answer_after = base::Milliseconds(5)};
  bool destroyed = false;
  const ControlResult result = Wait(&run, base::Seconds(2), &destroyed);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.value.FindBool("matched"), true);
  EXPECT_EQ(run.probes, 2);
  EXPECT_TRUE(destroyed);
}

TEST_F(WaitLoopTest, ReleasesTheSessionWhenNothingMatches) {
  Run run{.answer_after = base::Milliseconds(5)};
  bool destroyed = false;
  const ControlResult result = Wait(&run, base::Milliseconds(350), &destroyed);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.value.FindBool("matched"), false);
  EXPECT_GE(run.probes, 2);
  EXPECT_TRUE(destroyed);
}

// A probe slower than the poll interval used to overlap the next one, which
// overwrote it, so no answer was ever read.
TEST_F(WaitLoopTest, ASlowPageStillMatchesWithOneProbeAtATime) {
  Run run{.matching_probe = 3, .answer_after = base::Milliseconds(300)};
  bool destroyed = false;
  const ControlResult result = Wait(&run, base::Seconds(5), &destroyed);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.value.FindBool("matched"), true);
  EXPECT_EQ(run.most_running, 1);
  EXPECT_EQ(run.probes, 3);
  EXPECT_TRUE(destroyed);
}

TEST(PageKeyTest, EveryPrintableAsciiCharacterTypesItself) {
  for (char character = ' '; character <= '~'; ++character) {
    const std::string key(1, character);
    const std::optional<KeyStroke> stroke = ResolveKey(key, /*shift=*/false);
    ASSERT_TRUE(stroke.has_value()) << key;
    EXPECT_EQ(stroke->text, key);
  }
}

TEST(PageKeyTest, ShiftChangesOnlyTheCharacterWithAShiftedForm) {
  EXPECT_EQ(ResolveKey("a", /*shift=*/true)->text, "A");
  EXPECT_EQ(ResolveKey("1", /*shift=*/true)->text, "!");
  EXPECT_EQ(ResolveKey("/", /*shift=*/true)->text, "?");
  EXPECT_EQ(ResolveKey("?", /*shift=*/true)->text, "?");
  EXPECT_EQ(ResolveKey("A", /*shift=*/true)->text, "A");
}

TEST(PageKeyTest, AShortcutNamesTheLetterKeyWithoutShift) {
  const std::optional<KeyStroke> plain =
      ResolveKey("A", /*shift=*/false, /*shortcut=*/true);
  ASSERT_TRUE(plain.has_value());
  EXPECT_EQ(plain->key, "a");
  EXPECT_EQ(plain->code, "KeyA");
  EXPECT_FALSE(plain->needs_shift);
  EXPECT_EQ(ResolveKey("A", /*shift=*/true, /*shortcut=*/true)->key, "A");
  EXPECT_TRUE(ResolveKey("!", /*shift=*/false, /*shortcut=*/true)->needs_shift);
}

TEST(PageKeyTest, ShiftedCharactersCarryTheirKeyAndShift) {
  const std::optional<KeyStroke> exclamation = ResolveKey("!", /*shift=*/false);
  ASSERT_TRUE(exclamation.has_value());
  EXPECT_EQ(exclamation->code, "Digit1");
  EXPECT_EQ(exclamation->virtual_key_code, '1');
  EXPECT_TRUE(exclamation->needs_shift);
  EXPECT_FALSE(ResolveKey("a", /*shift=*/false)->needs_shift);
  EXPECT_TRUE(ResolveKey("A", /*shift=*/false)->needs_shift);
  EXPECT_TRUE(ResolveKey("?", /*shift=*/false)->needs_shift);
}

}  // namespace
}  // namespace ahoi::control
