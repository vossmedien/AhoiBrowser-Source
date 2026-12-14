// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// `batch` (P12): runs several tool calls of one connection in order. Every step
// takes the ordinary Dispatch() path, so the scope check, the revision and the
// audit line are the ones a single call would get.

#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_batch.h"
#include "ahoi/browser/control/control_server_core.h"
#include "base/functional/bind.h"
#include "base/time/time.h"

namespace ahoi::control {

ControlServer::Core::BatchRun::BatchRun() = default;
ControlServer::Core::BatchRun::BatchRun(BatchRun&&) = default;
ControlServer::Core::BatchRun& ControlServer::Core::BatchRun::operator=(
    BatchRun&&) = default;
ControlServer::Core::BatchRun::~BatchRun() = default;

Response ControlServer::Core::StartBatch(int64_t connection_id,
                                         const Request& request,
                                         bool* deferred) {
  BatchRequest parsed = ParseBatchRequest(request.params);
  if (!parsed.ok) {
    Response response = MakeErrorResponse(ErrorCode::kInvalidParams,
                                          std::move(parsed.message));
    response.id = request.id;
    return response;
  }
  BatchRun run;
  run.connection_id = connection_id;
  run.id = request.id;
  if (auto connection = connections_.find(connection_id);
      connection != connections_.end()) {
    run.client = connection->second.client;
  }
  for (const auto entry : request.params) {
    run.param_names.push_back(entry.first);
  }
  run.steps = std::move(parsed.steps);
  run.stop_on_error = parsed.stop_on_error;
  const int64_t key = ++next_batch_key_;
  batches_.emplace(key, std::move(run));
  *deferred = true;
  RunNextBatchStep(key);
  return Response();
}

void ControlServer::Core::RunNextBatchStep(int64_t batch_key) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto batch = batches_.find(batch_key);
  if (batch == batches_.end()) {
    return;
  }
  BatchRun& run = batch->second;
  auto connection = connections_.find(run.connection_id);
  if (connection == connections_.end() || run.next >= run.steps.size() ||
      run.close_after) {
    FinishBatch(batch_key);
    return;
  }

  const int64_t run_connection_id = run.connection_id;
  Request step;
  step.method = run.steps[run.next].method;
  step.params = run.steps[run.next].params.Clone();
  bool close_after = false;
  bool deferred = false;
  Response response = Dispatch(
      run.connection_id, connection->second, step, &close_after, &deferred,
      base::BindOnce(&ControlServer::Core::OnBatchStepDone,
                     weak_factory_.GetWeakPtr(), batch_key));
  if (deferred) {
    // CompleteDeferred() audits the step and calls OnBatchStepDone().
    return;
  }
  // The handler may have closed connections; nothing found above is reused.
  connection = connections_.find(run_connection_id);
  batch = batches_.find(batch_key);
  if (batch == batches_.end()) {
    return;
  }
  // A synchronous step is audited here, exactly as OnLine() would.
  RequestParseResult audited;
  audited.ok = true;
  audited.request = std::move(step);
  if (connection != connections_.end()) {
    RecordAudit(connection->second, audited, response);
  }
  if (close_after) {
    // The token went away mid-batch: answer what ran, then close.
    batch->second.close_after = true;
  }
  OnBatchStepDone(batch_key, std::move(response));
}

void ControlServer::Core::OnBatchStepDone(int64_t batch_key,
                                          Response response) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto batch = batches_.find(batch_key);
  if (batch == batches_.end()) {
    return;
  }
  BatchRun& run = batch->second;
  ++run.next;
  const bool keep_going = run.outcome.Add(response, run.stop_on_error);
  if (!keep_going) {
    run.next = run.steps.size() + 1;
  }
  // Steps run one at a time: a long batch of synchronous steps then does not
  // grow the stack, and other connections are served in between.
  ui_runner_->PostTask(FROM_HERE,
                       base::BindOnce(&ControlServer::Core::RunNextBatchStep,
                                      weak_factory_.GetWeakPtr(), batch_key));
}

void ControlServer::Core::FinishBatch(int64_t batch_key) {
  auto batch = batches_.find(batch_key);
  if (batch == batches_.end()) {
    return;
  }
  BatchRun run = std::move(batch->second);
  batches_.erase(batch);

  Response response;
  response.id = run.id;
  response.ok = true;
  const size_t total = run.steps.size();
  response.payload = std::move(run.outcome).Finish(total);
  response.revision = revision_;

  // The batch itself gets one line too. A client that disconnects mid-batch
  // drops the run (OnConnectionClosed) and with it this line; every step that
  // ran already has its own line, so the audit still shows what happened.
  AuditRecord record;
  record.time = base::Time::Now();
  record.client = run.client;
  record.method = kBatchMethod;
  record.params = std::move(run.param_names);
  record.scope_result = "ok";
  record.revision = revision_;
  audit_->Record(std::move(record));

  if (layer_ && connections_.contains(run.connection_id)) {
    layer_->Send(run.connection_id, SerializeResponse(response),
                 run.close_after);
  }
}

}  // namespace ahoi::control
