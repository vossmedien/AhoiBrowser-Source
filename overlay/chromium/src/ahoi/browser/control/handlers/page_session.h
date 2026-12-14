// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SESSION_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SESSION_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "url/gurl.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// One transient DevTools session for exactly one tab. It attaches on creation,
// forwards single commands and detaches in its destructor; nothing is cached
// between control calls.
class PageSession final : public content::DevToolsAgentHostClient {
 public:
  enum class Status {
    kOk,
    // The page did not answer within the command budget.
    kTimeout,
    // The protocol answered with an error, or the target went away.
    kFailed,
  };

  struct Outcome {
    Status status = Status::kFailed;
    base::DictValue value;
    std::string message;
  };

  struct AttachResult {
    std::unique_ptr<PageSession> session;
    std::string error_code;
    std::string error_message;
  };

  static AttachResult Attach(content::WebContents* contents);

  ~PageSession() override;

  PageSession(const PageSession&) = delete;
  PageSession& operator=(const PageSession&) = delete;

  // Starts one command. `done` runs exactly once on this sequence: with the
  // answer, with the timeout, or when the target closes. The session must stay
  // alive until then, so callers bind its owner into the completion.
  void Run(std::string_view method,
           base::DictValue params,
           base::TimeDelta timeout,
           base::OnceCallback<void(Outcome)> done);

  // content::DevToolsAgentHostClient:
  void DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                               base::span<const uint8_t> message) override;
  void AgentHostClosed(content::DevToolsAgentHost* agent_host) override;
  bool MayAttachToURL(const GURL& url, bool is_webui) override;
  bool IsTrusted() override;
  bool MayReadLocalFiles() override;
  bool MayWriteLocalFiles() override;
  std::string GetTypeForMetrics() override;

 private:
  PageSession();

  scoped_refptr<content::DevToolsAgentHost> agent_host_;
  std::optional<base::DictValue> response_;
  // Completes the pending call and drops the timer; `this` may be destroyed by
  // the completion, so nothing may run after it.
  void Finish(Outcome outcome);
  // Finish() from a later task. Chromium calls this client synchronously from
  // inside its own bookkeeping (e.g. InputInjector::OnInputEventAck runs
  // sendSuccess() before pop_front()); finishing there would let the caller
  // detach the session mid-frame and crash Chromium on a destroyed queue.
  void FinishSoon(Outcome outcome);

  int next_command_id_ = 1;
  int pending_command_id_ = 0;
  bool host_closed_ = false;
  base::OnceCallback<void(Outcome)> pending_done_;
  base::OneShotTimer timeout_timer_;
  base::WeakPtrFactory<PageSession> weak_factory_{this};
};

// Runs a `Runtime.evaluate` `command`, in the main frame or (Z7, C16) in the
// same-process subframe `frame_id` from `page.frames`. A subframe gets an
// isolated world of its own (Page.createIsolatedWorld): the DOM is the frame's,
// its page scripts' globals are not visible. The registry checked the frame's
// origin against the token's scopes before this runs.
void RunEvaluate(PageSession* session,
                 const std::string* frame_id,
                 base::DictValue command,
                 base::TimeDelta timeout,
                 base::OnceCallback<void(PageSession::Outcome)> done);

// Returns `text` as a JavaScript string literal. JSON string syntax is a subset
// of JavaScript's, so the JSON writer does the escaping.
std::string JsStringLiteral(std::string_view text);

// The message of a `Runtime.evaluate` exception, or an empty string.
std::string ExceptionMessage(const base::DictValue& exception_details);

// `job_failed` with the outcome's message, or `fallback` without one.
ControlResult FailedOutcome(const PageSession::Outcome& outcome,
                            std::string_view fallback);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SESSION_H_
