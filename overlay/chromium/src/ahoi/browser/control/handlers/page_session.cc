// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_session.h"

#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {

PageSession::PageSession() = default;

PageSession::AttachResult PageSession::Attach(content::WebContents* contents) {
  AttachResult result;
  scoped_refptr<content::DevToolsAgentHost> agent_host =
      content::DevToolsAgentHost::GetOrCreateFor(contents);
  if (!agent_host) {
    result.error_code = "not_found";
    result.error_message = "the tab has no inspectable page target";
    return result;
  }
  auto session = std::unique_ptr<PageSession>(new PageSession());
  session->agent_host_ = std::move(agent_host);
  if (!session->agent_host_->AttachClient(session.get())) {
    session->agent_host_.reset();
    result.error_code = "unsupported";
    result.error_message = "the page target refused a control session";
    return result;
  }
  result.session = std::move(session);
  return result;
}

PageSession::~PageSession() {
  if (agent_host_ && !host_closed_) {
    agent_host_->DetachClient(this);
  }
  agent_host_.reset();
}

void PageSession::Run(std::string_view method,
                      base::DictValue params,
                      base::TimeDelta timeout,
                      base::OnceCallback<void(Outcome)> done) {
  Outcome outcome;
  if (!agent_host_ || host_closed_) {
    outcome.message = "the page target is closed";
    std::move(done).Run(std::move(outcome));
    return;
  }
  if (timeout <= base::TimeDelta()) {
    timeout = base::Milliseconds(1);
  }

  const int command_id = next_command_id_++;
  base::DictValue command;
  command.Set("id", command_id);
  command.Set("method", std::string(method));
  command.Set("params", std::move(params));
  std::string message;
  if (!base::JSONWriter::Write(command, &message)) {
    outcome.message = "the DevTools command could not be encoded";
    std::move(done).Run(std::move(outcome));
    return;
  }

  pending_command_id_ = command_id;
  pending_done_ = std::move(done);
  response_.reset();
  // DevTools answers asynchronously; the budget is a plain delayed task on the
  // UI sequence, which runs here because the dispatch no longer nests a loop.
  timeout_timer_.Start(
      FROM_HERE, timeout,
      base::BindOnce(&PageSession::Finish, base::Unretained(this),
                     Outcome{Status::kTimeout,
                             base::DictValue(),
                             "the page did not answer within the command "
                             "budget"}));
  agent_host_->DispatchProtocolMessage(this, base::as_byte_span(message));
}

void PageSession::Finish(Outcome outcome) {
  timeout_timer_.Stop();
  pending_command_id_ = 0;
  response_.reset();
  auto done = std::move(pending_done_);
  if (done) {
    std::move(done).Run(std::move(outcome));
  }
}

void PageSession::FinishSoon(Outcome outcome) {
  // The timer must not race the posted answer into a second Finish().
  timeout_timer_.Stop();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&PageSession::Finish,
                                weak_factory_.GetWeakPtr(), std::move(outcome)));
}

void PageSession::DispatchProtocolMessage(
    content::DevToolsAgentHost* agent_host,
    base::span<const uint8_t> message) {
  if (pending_command_id_ == 0 || agent_host != agent_host_.get()) {
    return;
  }
  std::optional<base::Value> parsed = base::JSONReader::Read(
      base::as_string_view(message), base::JSON_REPLACE_INVALID_CHARACTERS);
  if (!parsed || !parsed->is_dict()) {
    return;
  }
  const base::DictValue& answer = parsed->GetDict();
  // Ignore protocol events and answers to commands this session no longer
  // waits for.
  if (answer.FindInt("id") != pending_command_id_) {
    return;
  }
  pending_command_id_ = 0;
  if (const base::DictValue* error = answer.FindDict("error")) {
    const std::string* text = error->FindString("message");
    FinishSoon(Outcome{Status::kFailed, base::DictValue(),
                   text ? *text : "the DevTools command failed"});
    return;
  }
  const base::DictValue* result = answer.FindDict("result");
  if (!result) {
    FinishSoon(Outcome{Status::kFailed, base::DictValue(),
                   "the DevTools answer carried no result"});
    return;
  }
  FinishSoon(Outcome{Status::kOk, result->Clone(), std::string()});
}

void PageSession::AgentHostClosed(content::DevToolsAgentHost* /*agent_host*/) {
  host_closed_ = true;
  FinishSoon(Outcome{Status::kFailed, base::DictValue(),
                 "the page target closed during the command"});
}

bool PageSession::MayAttachToURL(const GURL& url, bool /*is_webui*/) {
  return url.SchemeIsHTTPOrHTTPS();
}

bool PageSession::IsTrusted() {
  return false;
}

bool PageSession::MayReadLocalFiles() {
  return false;
}

bool PageSession::MayWriteLocalFiles() {
  return false;
}

std::string PageSession::GetTypeForMetrics() {
  return "Other";
}

void RunEvaluate(PageSession* session,
                 const std::string* frame_id,
                 base::DictValue command,
                 base::TimeDelta timeout,
                 base::OnceCallback<void(PageSession::Outcome)> done) {
  if (!frame_id) {
    session->Run("Runtime.evaluate", std::move(command), timeout,
                 std::move(done));
    return;
  }
  base::DictValue world;
  world.Set("frameId", *frame_id);
  world.Set("worldName", "ahoi-control");
  session->Run(
      "Page.createIsolatedWorld", std::move(world), timeout,
      base::BindOnce(
          [](PageSession* session, base::DictValue command,
             base::TimeDelta timeout,
             base::OnceCallback<void(PageSession::Outcome)> done,
             PageSession::Outcome outcome) {
            const std::optional<int> context =
                outcome.status == PageSession::Status::kOk
                    ? outcome.value.FindInt("executionContextId")
                    : std::nullopt;
            if (!context) {
              outcome.status = PageSession::Status::kFailed;
              if (outcome.message.empty()) {
                outcome.message = "the frame has no script context";
              }
              std::move(done).Run(std::move(outcome));
              return;
            }
            command.Set("contextId", *context);
            session->Run("Runtime.evaluate", std::move(command), timeout,
                         std::move(done));
          },
          session, std::move(command), timeout, std::move(done)));
}

std::string JsStringLiteral(std::string_view text) {
  std::string quoted;
  if (!base::JSONWriter::Write(base::Value(text), &quoted)) {
    return "null";
  }
  return quoted;
}

std::string ExceptionMessage(const base::DictValue& exception_details) {
  if (const base::DictValue* thrown = exception_details.FindDict("exception")) {
    if (const std::string* description = thrown->FindString("description")) {
      return *description;
    }
  }
  const std::string* summary = exception_details.FindString("text");
  return summary ? *summary : std::string();
}

ControlResult FailedOutcome(const PageSession::Outcome& outcome,
                            std::string_view fallback) {
  return ControlResult::Error(
      "job_failed",
      outcome.message.empty() ? std::string(fallback) : outcome.message);
}

}  // namespace ahoi::control
