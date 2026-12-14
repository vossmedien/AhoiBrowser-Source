// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_SUPPORT_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_SUPPORT_H_

// Shared plumbing of the page input tools (`page.click`, `page.type`,
// `page.key` and the pointer tools of Z7): parameter checks, the transient
// DevTools session, the page-side target lookup and element references.
// Internal to handlers/page_*_actions.cc.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/control/handlers/page_session.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/values.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control::input {

// Budget for one DevTools round trip. The handlers run on the UI thread, so a
// page that stops answering fails its own call instead of freezing the browser.
inline constexpr base::TimeDelta kInputBudget = base::Milliseconds(5000);

// Answers the call with a finished error. Callers `return Fail(...)` so the
// request cannot continue past a rejected parameter.
void Fail(DeferredCompletion done, std::string_view code, std::string message);

// A present string member that must be non-empty and within `max_bytes`. On
// failure it answers `done` and returns false.
bool ReadStringOrFail(const ControlParams& params,
                      std::string_view key,
                      size_t max_bytes,
                      std::string* out,
                      DeferredCompletion& done);

// Answers `done` with `unsupported` and returns true for a page the session
// must not drive (WebUI, internal pages, files).
bool RejectUrlOrFail(const content::WebContents& contents,
                     DeferredCompletion& done);

// Attaches one transient session; on failure answers `done` and returns null.
std::unique_ptr<PageSession> AttachOrFail(content::WebContents* contents,
                                          DeferredCompletion& done);

// The schema's success answer of every input tool.
ControlResult OkResult();

// Completes a pipeline exactly once and drops its state, including the session.
template <typename State>
void Finish(std::shared_ptr<State> state, ControlResult result) {
  auto done = std::move(state->done);
  if (done) {
    std::move(done).Run(std::move(result));
  }
}

// A `Runtime.evaluate` that returns one small JSON object by value.
base::DictValue LookupCommand(std::string expression);

// Parses the answer of a lookup (`Runtime.evaluate` or `Runtime.callFunctionOn`
// with `returnByValue`). On a failure the error is returned and the caller
// finishes the pipeline with it; a missing target is `not_found`, an
// unreachable one `job_failed`.
struct LookupAnswer {
  std::optional<base::DictValue> value;
  ControlResult error;
};
LookupAnswer ParseLookup(PageSession::Outcome outcome);

// Lookup answer or finish: on `std::nullopt` the pipeline is already finished.
template <typename State>
std::optional<base::DictValue> ResolveLookup(std::shared_ptr<State> state,
                                             PageSession::Outcome outcome) {
  LookupAnswer answer = ParseLookup(std::move(outcome));
  if (!answer.value) {
    Finish(std::move(state), std::move(answer.error));
  }
  return std::move(answer.value);
}

// --- Targets -----------------------------------------------------------------
// A target is a CSS selector, a visible text, or (P12) a reference `e<N>` from
// `page.snapshot`. The page-side bodies work on `el`, so the selector form and
// the reference form share them.

// JavaScript that resolves `el` from the caller's selector.
std::string SelectorLookup(std::string_view selector);
// Scrolls `el` into view and proves its centre is not covered. Answers
// `{ok: true, x, y}` in the coordinates of `el`'s own frame.
std::string ClickTargetBody();
// Focuses `el` and, with `clear`, selects its content for replacement.
std::string FocusBody(bool clear);

// `(() => {...})()` for Runtime.evaluate.
std::string ClickTargetExpression(std::string_view selector,
                                  std::string_view text);
std::string FocusExpression(std::string_view selector, bool clear);

// `function () {...}` for Runtime.callFunctionOn on a referenced node; a text
// node stands for its parent element.
std::string RefFunction(std::string_view body);

// Reads `ref` ("e" followed by a positive DevTools backend node id). Returns
// nullopt without touching `done` when the member is absent; answers
// `invalid_params` and sets `*failed` for a malformed one.
std::optional<int> ReadRefOrFail(const ControlParams& params,
                                 std::string_view key,
                                 DeferredCompletion& done,
                                 bool* failed);

// Runs `function_declaration` on the referenced node: DOM.resolveNode, then
// Runtime.callFunctionOn with `returnByValue`. A stale reference (the node is
// gone or the document changed) answers `not_found`.
void CallOnRef(PageSession* session,
               int backend_node_id,
               std::string function_declaration,
               base::OnceCallback<void(PageSession::Outcome)> done);

// The centre of the referenced node in main-frame viewport CSS pixels, the
// space Input.dispatchMouseEvent uses, also for nodes inside a same-process
// subframe (DOM.getContentQuads). Answers nullopt plus an error result.
struct PointAnswer {
  std::optional<std::pair<double, double>> point;
  ControlResult error;
};
void RefCenter(PageSession* session,
               int backend_node_id,
               base::OnceCallback<void(PointAnswer)> done);

}  // namespace ahoi::control::input

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_INPUT_SUPPORT_H_
