// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_TYPES_H_
#define AHOI_BROWSER_CONTROL_CONTROL_TYPES_H_

#include <string>
#include <utility>

#include "base/values.h"

namespace ahoi::control {

// One ACP request's parameters, already parsed from JSON.
using ControlParams = base::DictValue;

// The outcome of one control action. `ok == false` carries a stable error code
// from schemas/control-tools.json and a human readable message; the server
// turns it into the JSON-RPC error object. Handlers never throw and never
// return partial state: a failed action leaves the browser unchanged.
struct ControlResult {
  bool ok = false;
  base::DictValue value;
  std::string error_code;
  std::string error_message;

  static ControlResult Success(base::DictValue value) {
    ControlResult result;
    result.ok = true;
    result.value = std::move(value);
    return result;
  }

  static ControlResult Error(std::string code, std::string message) {
    ControlResult result;
    result.ok = false;
    result.error_code = std::move(code);
    result.error_message = std::move(message);
    return result;
  }
};

// Options of one `events.subscribe` call (Z8). Both default to the private
// form: addresses lose their query and fragment, and private windows send
// nothing. `include_private` is only ever set from the token's `read_private`
// scope, never from a parameter.
struct EventSubscriptionOptions {
  bool full_urls = false;
  bool include_private = false;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_TYPES_H_
