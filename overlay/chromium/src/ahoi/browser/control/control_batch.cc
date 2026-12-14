// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_batch.h"

#include <optional>
#include <string>
#include <utility>

#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"

namespace ahoi::control {
namespace {

BatchRequest Invalid(std::string message) {
  BatchRequest request;
  request.ok = false;
  request.message = std::move(message);
  return request;
}

// Serialized size of one value; a value the writer refuses counts as over the
// budget, so it is never sent.
size_t JsonSize(const base::Value& value) {
  std::optional<std::string> json = base::WriteJson(value);
  return json ? json->size() : kMaxBatchResultBytes + 1;
}

}  // namespace

BatchRequest::BatchRequest() = default;
BatchRequest::BatchRequest(BatchRequest&&) = default;
BatchRequest& BatchRequest::operator=(BatchRequest&&) = default;
BatchRequest::~BatchRequest() = default;

BatchRequest ParseBatchRequest(const base::DictValue& params) {
  for (const auto entry : params) {
    if (entry.first != "steps" && entry.first != "stopOnError") {
      return Invalid("unknown batch parameter: " + entry.first);
    }
  }
  BatchRequest request;
  if (const base::Value* stop = params.Find("stopOnError")) {
    if (!stop->is_bool()) {
      return Invalid("stopOnError must be a boolean");
    }
    request.stop_on_error = stop->GetBool();
  }
  const base::ListValue* steps = params.FindList("steps");
  if (!steps || steps->empty()) {
    return Invalid("steps must be a non-empty list");
  }
  if (steps->size() > kMaxBatchSteps) {
    return Invalid("steps must not exceed " +
                   base::NumberToString(kMaxBatchSteps) + " entries");
  }
  for (size_t index = 0; index < steps->size(); ++index) {
    const std::string where = "step " + base::NumberToString(index);
    const base::DictValue* step = (*steps)[index].GetIfDict();
    if (!step) {
      return Invalid(where + " must be an object");
    }
    for (const auto entry : *step) {
      if (entry.first != "method" && entry.first != "params") {
        return Invalid(where + " has an unknown member: " + entry.first);
      }
    }
    const std::string* method = step->FindString("method");
    if (!method || method->empty() || method->size() > kMaxBatchMethodBytes) {
      return Invalid(where + " needs a method of 1 to 128 bytes");
    }
    if (*method == kBatchMethod || *method == kSessionHelloMethod) {
      return Invalid(where + " cannot call " + *method);
    }
    BatchStep parsed;
    parsed.method = *method;
    if (const base::Value* step_params = step->Find("params")) {
      if (!step_params->is_dict()) {
        return Invalid(where + " params must be an object");
      }
      parsed.params = step_params->GetDict().Clone();
    }
    request.steps.push_back(std::move(parsed));
  }
  request.ok = true;
  return request;
}

BatchOutcome::BatchOutcome() = default;
BatchOutcome::BatchOutcome(BatchOutcome&&) = default;
BatchOutcome& BatchOutcome::operator=(BatchOutcome&&) = default;
BatchOutcome::~BatchOutcome() = default;

bool BatchOutcome::Add(const Response& response, bool stop_on_error) {
  base::DictValue entry;
  entry.Set("ok", response.ok && !response.error.has_value());
  if (response.revision.has_value()) {
    entry.Set("revision", *response.revision);
  }
  bool keep_going = true;
  if (response.ok && !response.error.has_value()) {
    base::Value result(response.payload.Clone());
    const size_t size = JsonSize(result);
    if (bytes_ + size > kMaxBatchResultBytes) {
      // The step ran; only its answer is too large to carry.
      entry.Set("resultOmitted", "too_large");
      keep_going = false;
    } else {
      bytes_ += size;
      entry.Set("result", std::move(result));
    }
  } else {
    ++failed_;
    base::DictValue error;
    error.Set("code", ErrorCodeToString(
                          response.error.value_or(ErrorCode::kInternal)));
    error.Set("message", response.message);
    if (!response.data.empty()) {
      error.Set("data", response.data.Clone());
    }
    bytes_ += response.message.size();
    entry.Set("error", std::move(error));
    keep_going = !stop_on_error;
  }
  ++completed_;
  results_.Append(std::move(entry));
  return keep_going && bytes_ <= kMaxBatchResultBytes;
}

base::DictValue BatchOutcome::Finish(size_t total_steps) && {
  base::DictValue value;
  value.Set("completed", static_cast<int>(completed_));
  value.Set("failed", static_cast<int>(failed_));
  value.Set("stopped", completed_ < total_steps);
  value.Set("results", std::move(results_));
  return value;
}

}  // namespace ahoi::control
