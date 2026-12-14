// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_BATCH_H_
#define AHOI_BROWSER_CONTROL_CONTROL_BATCH_H_

#include <cstddef>
#include <string>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "base/values.h"

namespace ahoi::control {

// `batch` (P12): several tool calls in one request, run strictly in order.
// The server implements it next to `session.hello`; this file holds the pure
// parts (parameter checks and the answer), so they are testable without a
// socket.
//
// Every step goes through the ordinary dispatch: its scope is checked on its
// own, a mutation stamps its own revision and the audit writes one line per
// step plus one for the batch. A batch therefore never widens a token.
inline constexpr char kBatchMethod[] = "batch";
inline constexpr size_t kMaxBatchSteps = 50;
inline constexpr size_t kMaxBatchMethodBytes = 128;
// The answer must stay below the 4 MiB frame limit after JSON escaping; a step
// whose result would cross this budget is reported without its result and ends
// the batch.
inline constexpr size_t kMaxBatchResultBytes = 3u * 1024u * 1024u;

struct BatchStep {
  std::string method;
  base::DictValue params;
};

struct BatchRequest {
  BatchRequest();
  BatchRequest(BatchRequest&&);
  BatchRequest& operator=(BatchRequest&&);
  ~BatchRequest();

  bool ok = false;
  std::string message;
  std::vector<BatchStep> steps;
  bool stop_on_error = true;
};

// Reads `{"steps": [{"method": <string>, "params": {...}}, ...],
// "stopOnError": <bool, default true>}`. Rejects an empty or oversized list, a
// step without a method, a nested `batch`, `session.hello` and unknown step
// members (a step `request_id` would suggest idempotency the batch does not
// offer).
BatchRequest ParseBatchRequest(const base::DictValue& params);

// Collects the step answers into
//   {"results": [{"ok", "result"|"error"|"resultOmitted", "revision"?}],
//    "completed": <int>, "failed": <int>, "stopped": <bool>}.
// `results[i]` answers `steps[i]`; the caller has the steps, so an entry does
// not repeat index or method (#72: every character is read by an agent).
class BatchOutcome {
 public:
  BatchOutcome();
  BatchOutcome(BatchOutcome&&);
  BatchOutcome& operator=(BatchOutcome&&);
  ~BatchOutcome();

  // Appends the answer of the next step. Returns false when the batch must
  // not continue: the step failed and `stop_on_error` is set, or the size
  // budget is used up.
  bool Add(const Response& response, bool stop_on_error);

  // The final payload. `stopped` is true when steps were left out.
  base::DictValue Finish(size_t total_steps) &&;

  size_t completed() const { return completed_; }
  size_t failed() const { return failed_; }

 private:
  base::ListValue results_;
  size_t bytes_ = 0;
  size_t completed_ = 0;
  size_t failed_ = 0;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_BATCH_H_
