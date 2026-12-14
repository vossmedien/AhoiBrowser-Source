// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_actions.h"
#include "ahoi/browser/control/handlers/page_session.h"
#include "ahoi/browser/control/control_protocol.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/containers/span.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

// Protocol limits. The ACP transport caps one message at 4 MiB, and base64
// grows by 4/3, so a screenshot must stay well below that.
constexpr size_t kMaxExpressionBytes = 1024 * 1024;
constexpr size_t kMaxWaitPatternBytes = 2048;
constexpr size_t kMaxScreenshotBytes = 3 * 1024 * 1024;
constexpr size_t kMaxContentBytes = 3 * 1024 * 1024;

// Per-tool budgets for one DevTools round trip. The handlers run on the UI
// thread, so these stay short; a slower page fails with `job_failed` instead of
// freezing the browser.
constexpr base::TimeDelta kEvaluateBudget = base::Milliseconds(5000);
constexpr base::TimeDelta kContentBudget = base::Milliseconds(5000);
constexpr base::TimeDelta kScreenshotBudget = base::Milliseconds(15000);
constexpr base::TimeDelta kDefaultWaitBudget = base::Milliseconds(5000);
constexpr base::TimeDelta kWaitPollInterval = base::Milliseconds(100);
constexpr int kMaxWaitTimeoutMs = 60000;
// The renderer terminates a slow evaluation itself, slightly before the
// browser-side deadline, so the answer is a protocol error rather than a
// timeout.
constexpr int kRendererTimeoutMarginMs = 250;

bool ReadBoolParam(const ControlParams& params,
                   std::string_view key,
                   bool fallback,
                   bool* out) {
  if (!params.contains(key)) {
    *out = fallback;
    return true;
  }
  const std::optional<bool> value = params.FindBool(key);
  if (!value) {
    return false;
  }
  *out = *value;
  return true;
}

bool ReadIntParam(const ControlParams& params,
                  std::string_view key,
                  int fallback,
                  int* out) {
  if (!params.contains(key)) {
    *out = fallback;
    return true;
  }
  const std::optional<int> value = params.FindInt(key);
  if (!value) {
    return false;
  }
  *out = *value;
  return true;
}

std::optional<ControlResult> RejectUnsupportedUrl(
    const content::WebContents& contents) {
  if (contents.GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return ControlResult::Error("unsupported",
                              "only http(s) pages can be inspected");
}

std::string WaitExpression(std::string_view kind, std::string_view pattern) {
  const std::string quoted = JsStringLiteral(pattern);
  if (kind == "selector") {
    return "(() => !!document.querySelector(" + quoted + "))()";
  }
  if (kind == "text") {
    return "(() => { const body = document.body; return !!body && "
           "body.innerText.includes(" +
           quoted + "); })()";
  }
  // `urlPattern` is a substring test unless it contains `*`, which matches any
  // run of characters.
  return R"JS((() => {
  const href = location.href;
  const pattern = )JS" +
         quoted + R"JS(;
  if (!pattern.includes('*')) {
    return href.includes(pattern);
  }
  const escaped = pattern.replace(/[.+?^${}()|[\]\\]/g, '\\$&')
                         .replace(/\*/g, '.*');
  return new RegExp('^' + escaped + '$').test(href);
})())JS";
}

}  // namespace

void Evaluate(content::WebContents* contents,
              const ControlParams& params,
              DeferredCompletion done) {
  if (!contents) {
    std::move(done).Run(ControlResult::Error("not_found", "the tab has no page"));
    return;
  }
  const std::string* expression = params.FindString("expression");
  if (!expression || expression->empty()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "expression must be a non-empty string"));
    return;
  }
  if (expression->size() > kMaxExpressionBytes) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "expression exceeds 1048576 bytes"));
    return;
  }
  bool await_promise = true;
  if (!ReadBoolParam(params, "awaitPromise", true, &await_promise)) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "awaitPromise must be a boolean"));
    return;
  }
  if (std::optional<ControlResult> rejected = RejectUnsupportedUrl(*contents)) {
    std::move(done).Run(*std::move(rejected));
    return;
  }

  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return;
  }

  base::DictValue command;
  command.Set("expression", *expression);
  command.Set("silent", true);
  command.Set("includeCommandLineAPI", false);
  command.Set("userGesture", false);
  command.Set("returnByValue", true);
  command.Set("awaitPromise", await_promise);
  command.Set("timeout", static_cast<int>(kEvaluateBudget.InMilliseconds()) -
                             kRendererTimeoutMarginMs);

  std::unique_ptr<PageSession> session = std::move(attach.session);
  PageSession* raw_session = session.get();
  RunEvaluate(
      raw_session, params.FindString("frameId"), std::move(command),
      kEvaluateBudget,
      base::BindOnce(
          [](DeferredCompletion done, std::unique_ptr<PageSession> keepalive,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              std::move(done).Run(
                  FailedOutcome(outcome, "the evaluation failed"));
              return;
            }
            if (const base::DictValue* exception =
                    outcome.value.FindDict("exceptionDetails")) {
              std::string message = ExceptionMessage(*exception);
              std::move(done).Run(ControlResult::Error(
                  "job_failed",
                  message.empty() ? "the expression threw" : message));
              return;
            }
            const base::DictValue* remote = outcome.value.FindDict("result");
            if (!remote) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the page returned no evaluation result"));
              return;
            }
            base::Value value;
            if (const base::Value* by_value = remote->Find("value")) {
              value = by_value->Clone();
            } else if (const std::string* unserializable =
                           remote->FindString("unserializableValue")) {
              value = base::Value(*unserializable);
            }
            base::DictValue result;
            result.Set("value", std::move(value));
            std::move(done).Run(ControlResult::Success(std::move(result)));
          },
          std::move(done), std::move(session)));
}

void Screenshot(content::WebContents* contents,
                const ControlParams& params,
                DeferredCompletion done) {
  if (!contents) {
    std::move(done).Run(ControlResult::Error("not_found", "the tab has no page"));
    return;
  }
  bool full_page = false;
  if (!ReadBoolParam(params, "fullPage", false, &full_page)) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "fullPage must be a boolean"));
    return;
  }
  if (params.contains("format")) {
    const std::string* format = params.FindString("format");
    if (!format || *format != "png") {
      std::move(done).Run(
          ControlResult::Error("invalid_params", "format must be \"png\""));
      return;
    }
  }
  if (std::optional<ControlResult> rejected = RejectUnsupportedUrl(*contents)) {
    std::move(done).Run(*std::move(rejected));
    return;
  }

  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return;
  }

  base::DictValue command;
  command.Set("format", "png");
  command.Set("fromSurface", true);
  command.Set("captureBeyondViewport", full_page);
  command.Set("optimizeForSpeed", true);

  std::unique_ptr<PageSession> session = std::move(attach.session);
  session->Run(
      "Page.captureScreenshot", std::move(command), kScreenshotBudget,
      base::BindOnce(
          [](DeferredCompletion done, std::unique_ptr<PageSession> keepalive,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              std::move(done).Run(
                  FailedOutcome(outcome, "the screenshot failed"));
              return;
            }
            const std::string* encoded = outcome.value.FindString("data");
            if (!encoded || encoded->empty()) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the page returned no screenshot data"));
              return;
            }
            std::optional<std::vector<uint8_t>> png = base::Base64Decode(*encoded);
            if (!png || png->empty()) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the screenshot payload was not base64"));
              return;
            }
            if (png->size() > kMaxScreenshotBytes) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed",
                  "the screenshot exceeds 3 MiB; capture the viewport"));
              return;
            }
            std::optional<PixelSize> size = ReadPngSize(*png);
            if (!size) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the screenshot payload was not a PNG"));
              return;
            }
            base::DictValue result;
            result.Set("dataBase64", *encoded);
            result.Set("width", size->width);
            result.Set("height", size->height);
            std::move(done).Run(ControlResult::Success(std::move(result)));
          },
          std::move(done), std::move(session)));
}

void Content(content::WebContents* contents,
             const ControlParams& params,
             DeferredCompletion done) {
  if (!contents) {
    std::move(done).Run(ControlResult::Error("not_found", "the tab has no page"));
    return;
  }
  std::string format = "html";
  if (params.contains("format")) {
    const std::string* requested = params.FindString("format");
    if (!requested || (*requested != "html" && *requested != "text")) {
      std::move(done).Run(ControlResult::Error(
          "invalid_params", "format must be \"html\" or \"text\""));
      return;
    }
    format = *requested;
  }
  if (std::optional<ControlResult> rejected = RejectUnsupportedUrl(*contents)) {
    std::move(done).Run(*std::move(rejected));
    return;
  }

  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return;
  }

  base::DictValue command;
  command.Set("expression",
              format == "html"
                  ? "document.documentElement ? "
                    "document.documentElement.outerHTML : \"\""
                  : "document.body ? document.body.innerText : \"\"");
  command.Set("silent", true);
  command.Set("includeCommandLineAPI", false);
  command.Set("userGesture", false);
  command.Set("returnByValue", true);
  command.Set("awaitPromise", false);

  std::unique_ptr<PageSession> session = std::move(attach.session);
  PageSession* raw_session = session.get();
  RunEvaluate(
      raw_session, params.FindString("frameId"), std::move(command),
      kContentBudget,
      base::BindOnce(
          [](DeferredCompletion done, std::string format,
             std::unique_ptr<PageSession> keepalive,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              std::move(done).Run(
                  FailedOutcome(outcome, "reading the page content failed"));
              return;
            }
            if (const base::DictValue* exception =
                    outcome.value.FindDict("exceptionDetails")) {
              std::string message = ExceptionMessage(*exception);
              std::move(done).Run(ControlResult::Error(
                  "job_failed", message.empty()
                                    ? "reading the page content threw"
                                    : message));
              return;
            }
            const base::DictValue* remote = outcome.value.FindDict("result");
            const base::Value* value = remote ? remote->Find("value") : nullptr;
            if (!value || !value->is_string()) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the page returned no text content"));
              return;
            }
            if (value->GetString().size() > kMaxContentBytes) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed",
                  "the page content exceeds 3 MiB; query a narrower part"));
              return;
            }
            base::DictValue result;
            result.Set("format", format);
            result.Set("content", value->GetString());
            std::move(done).Run(ControlResult::Success(std::move(result)));
          },
          std::move(done), format, std::move(session)));
}

namespace {

// `page.wait_for` polls the page until the pattern matches or the budget is
// spent. The next probe starts only from the answer to the previous one, so at
// most one runs at a time, and a one-shot timer drops its task, and with it the
// state and the probe, when it stops.
struct WaitLoopState {
  WaitProbe probe;
  DeferredCompletion done;
  base::TimeTicks deadline;
  base::OneShotTimer timer;
  int probes = 0;
};

void FinishWaitLoop(std::shared_ptr<WaitLoopState> state, ControlResult result) {
  state->timer.Stop();
  auto done = std::move(state->done);
  if (done) {
    std::move(done).Run(std::move(result));
  }
}

void FinishMatched(std::shared_ptr<WaitLoopState> state, bool matched) {
  base::DictValue result;
  result.Set("matched", matched);
  FinishWaitLoop(std::move(state), ControlResult::Success(std::move(result)));
}

void RunWaitProbe(std::shared_ptr<WaitLoopState> state);

void OnWaitProbeAnswered(std::shared_ptr<WaitLoopState> state,
                         PageSession::Outcome outcome) {
  if (outcome.status == PageSession::Status::kFailed) {
    FinishWaitLoop(std::move(state),
                   FailedOutcome(outcome, "the wait probe failed"));
    return;
  }
  if (outcome.status == PageSession::Status::kTimeout) {
    FinishMatched(std::move(state), false);
    return;
  }
  if (const base::DictValue* exception =
          outcome.value.FindDict("exceptionDetails")) {
    std::string message = ExceptionMessage(*exception);
    FinishWaitLoop(
        std::move(state),
        ControlResult::Error(
            "job_failed", message.empty() ? "the wait probe threw" : message));
    return;
  }
  const base::DictValue* remote = outcome.value.FindDict("result");
  const base::Value* value = remote ? remote->Find("value") : nullptr;
  if (!value || !value->is_bool()) {
    FinishWaitLoop(std::move(state),
                   ControlResult::Error(
                       "job_failed",
                       "the page did not answer the wait probe with a boolean"));
    return;
  }
  if (value->GetBool()) {
    FinishMatched(std::move(state), true);
    return;
  }
  const base::TimeDelta pause =
      std::min(kWaitPollInterval, state->deadline - base::TimeTicks::Now());
  if (pause <= base::TimeDelta()) {
    FinishMatched(std::move(state), false);
    return;
  }
  base::OneShotTimer& timer = state->timer;
  timer.Start(FROM_HERE, pause, base::BindOnce(&RunWaitProbe, std::move(state)));
}

void RunWaitProbe(std::shared_ptr<WaitLoopState> state) {
  const base::TimeDelta remaining = state->deadline - base::TimeTicks::Now();
  if (state->probes > 0 && remaining <= base::TimeDelta()) {
    FinishMatched(std::move(state), false);
    return;
  }
  ++state->probes;
  // `timeoutMs == 0` still probes once with the smallest useful budget.
  const WaitProbe probe = state->probe;
  probe.Run(std::max(remaining, base::Milliseconds(1)),
            base::BindOnce(&OnWaitProbeAnswered, std::move(state)));
}

void ProbePage(PageSession* session,
               const std::string& expression,
               base::TimeDelta budget,
               base::OnceCallback<void(PageSession::Outcome)> answer) {
  base::DictValue command;
  command.Set("expression", expression);
  command.Set("silent", true);
  command.Set("includeCommandLineAPI", false);
  command.Set("userGesture", false);
  command.Set("returnByValue", true);
  command.Set("awaitPromise", false);
  session->Run("Runtime.evaluate", std::move(command), budget,
               std::move(answer));
}

}  // namespace

void RunWaitLoop(WaitProbe probe,
                 base::TimeTicks deadline,
                 DeferredCompletion done) {
  auto state = std::make_shared<WaitLoopState>();
  state->probe = std::move(probe);
  state->done = std::move(done);
  state->deadline = deadline;
  RunWaitProbe(std::move(state));
}

void WaitFor(content::WebContents* contents,
             const ControlParams& params,
             DeferredCompletion done) {
  if (!contents) {
    std::move(done).Run(ControlResult::Error("not_found", "the tab has no page"));
    return;
  }

  std::string kind;
  const std::string* pattern = nullptr;
  for (std::string_view key : {"selector", "text", "urlPattern"}) {
    if (!params.contains(key)) {
      continue;
    }
    if (!kind.empty()) {
      std::move(done).Run(ControlResult::Error(
          "invalid_params",
          "only one of selector, text and urlPattern may be set"));
      return;
    }
    const std::string* value = params.FindString(key);
    if (!value || value->empty()) {
      std::move(done).Run(ControlResult::Error(
          "invalid_params", std::string(key) + " must be a non-empty string"));
      return;
    }
    if (value->size() > kMaxWaitPatternBytes) {
      std::move(done).Run(ControlResult::Error(
          "invalid_params", std::string(key) + " exceeds 2048 bytes"));
      return;
    }
    kind = std::string(key);
    pattern = value;
  }
  if (kind.empty()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params",
        "one of selector, text and urlPattern is required"));
    return;
  }

  int timeout_ms = static_cast<int>(kDefaultWaitBudget.InMilliseconds());
  if (!ReadIntParam(params, "timeoutMs", timeout_ms, &timeout_ms)) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "timeoutMs must be an integer"));
    return;
  }
  if (timeout_ms < 0 || timeout_ms > kMaxWaitTimeoutMs) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "timeoutMs must be between 0 and 60000"));
    return;
  }
  if (std::optional<ControlResult> rejected = RejectUnsupportedUrl(*contents)) {
    std::move(done).Run(*std::move(rejected));
    return;
  }

  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return;
  }

  // The probe owns the session: the loop drops it with its last reference,
  // which detaches the client.
  RunWaitLoop(base::BindRepeating(&ProbePage,
                                  base::Owned(std::move(attach.session)),
                                  WaitExpression(kind, *pattern)),
              base::TimeTicks::Now() + base::Milliseconds(timeout_ms),
              std::move(done));
}

std::optional<PixelSize> ReadPngSize(base::span<const uint8_t> bytes) {
  // Signature, IHDR chunk length and type, width, height: 24 bytes.
  constexpr uint8_t kPngSignature[] = {0x89, 0x50, 0x4E, 0x47,
                                       0x0D, 0x0A, 0x1A, 0x0A};
  constexpr size_t kPngHeaderSize = 24;
  if (bytes.size() < kPngHeaderSize) {
    return std::nullopt;
  }
  if (!std::equal(std::begin(kPngSignature), std::end(kPngSignature),
                  bytes.begin())) {
    return std::nullopt;
  }
  if (bytes[12] != 'I' || bytes[13] != 'H' || bytes[14] != 'D' ||
      bytes[15] != 'R') {
    return std::nullopt;
  }
  const auto read_big_endian = [&bytes](size_t offset) {
    return (static_cast<uint32_t>(bytes[offset]) << 24) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 8) |
           static_cast<uint32_t>(bytes[offset + 3]);
  };
  const uint32_t width = read_big_endian(16);
  const uint32_t height = read_big_endian(20);
  if (width == 0 || height == 0 || width > 0x7FFFFFFF || height > 0x7FFFFFFF) {
    return std::nullopt;
  }
  return PixelSize{static_cast<int>(width), static_cast<int>(height)};
}

}  // namespace ahoi::control
