// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_pointer_actions.h"

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/page_input_support.h"
#include "ahoi/browser/control/handlers/page_session.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

using input::AttachOrFail;
using input::CallOnRef;
using input::Fail;
using input::Finish;
using input::kInputBudget;
using input::LookupCommand;
using input::OkResult;
using input::ReadRefOrFail;
using input::RefCenter;
using input::RefFunction;
using input::RejectUrlOrFail;
using input::ResolveLookup;

constexpr int kDefaultDragSteps = 10;
constexpr int kMaxDragSteps = 50;
constexpr double kMaxScrollDelta = 100000.0;
constexpr size_t kMaxOptionTextBytes = 2048;
constexpr int kMaxOptionIndex = 100000;

struct Point {
  double x = 0.0;
  double y = 0.0;
};

// A target as the caller named it: a reference or a viewport point.
struct Target {
  std::optional<int> ref;
  std::optional<Point> point;
  bool present() const { return ref.has_value() || point.has_value(); }
};

// Keeps the session and the completion alive across all steps of one call.
struct PointerState {
  std::unique_ptr<PageSession> session;
  DeferredCompletion done;
  std::vector<base::DictValue> events;
  size_t next_event = 0;
  bool want_checked = true;
};

using StatePtr = std::shared_ptr<PointerState>;
using PointNext = base::OnceCallback<void(StatePtr, Point)>;
using StateNext = base::OnceCallback<void(StatePtr)>;

// --- Parameters ---------------------------------------------------------------

// Reads a point from `x_key` + `y_key`. Absent members leave `*out` empty; a
// half-given or invalid point answers `done` and returns false.
bool ReadPointOrFail(const ControlParams& params,
                     std::string_view x_key,
                     std::string_view y_key,
                     std::optional<Point>* out,
                     DeferredCompletion& done) {
  const bool has_x = params.contains(x_key);
  if (has_x != params.contains(y_key)) {
    Fail(std::move(done), "invalid_params",
         std::string(x_key) + " and " + std::string(y_key) +
             " must be set together");
    return false;
  }
  if (!has_x) {
    return true;
  }
  Point point;
  for (std::string_view key : {x_key, y_key}) {
    const std::optional<double> value = params.FindDouble(key);
    if (!value || !std::isfinite(*value) || *value < 0.0) {
      Fail(std::move(done), "invalid_params",
           std::string(key) + " must be a non-negative number");
      return false;
    }
    (key == x_key ? point.x : point.y) = *value;
  }
  *out = point;
  return true;
}

// Reads a target from a reference member and a point pair; at most one form.
bool ReadTargetOrFail(const ControlParams& params,
                      std::string_view ref_key,
                      std::string_view x_key,
                      std::string_view y_key,
                      Target* out,
                      DeferredCompletion& done) {
  bool bad_ref = false;
  out->ref = ReadRefOrFail(params, ref_key, done, &bad_ref);
  if (bad_ref || !ReadPointOrFail(params, x_key, y_key, &out->point, done)) {
    return false;
  }
  if (out->ref && out->point) {
    Fail(std::move(done), "invalid_params",
         "only one of " + std::string(ref_key) + " and " + std::string(x_key) +
             "/" + std::string(y_key) + " may be set");
    return false;
  }
  return true;
}

// Checks the page and attaches the session; null when `done` was answered.
StatePtr StartOrFail(content::WebContents* contents, DeferredCompletion& done) {
  if (RejectUrlOrFail(*contents, done)) {
    return nullptr;
  }
  std::unique_ptr<PageSession> session = AttachOrFail(contents, done);
  if (!session) {
    return nullptr;
  }
  auto state = std::make_shared<PointerState>();
  state->session = std::move(session);
  state->done = std::move(done);
  return state;
}

// --- Page-side bodies ---------------------------------------------------------

// The destination of a drag must already be visible: scrolling it into view
// would move the source that was pressed a moment earlier.
std::string VisibleTargetBody() {
  return "  const box = el.getBoundingClientRect();\n"
         "  if (!box || box.width <= 0 || box.height <= 0)\n"
         "    return {ok: false, reason: \"the target has no visible box\"};\n"
         "  const x = box.left + box.width / 2;\n"
         "  const y = box.top + box.height / 2;\n"
         "  if (!el.ownerDocument.elementFromPoint(x, y))\n"
         "    return {ok: false, reason:\n"
         "        \"the target is outside the viewport; scroll it into view\"};\n"
         "  return {ok: true, x: x, y: y};\n";
}

// An element that the browser would drag natively (draggable="true", links,
// images) starts a system drag loop instead of pointer events.
constexpr char kNativeDragCheck[] =
    "  for (let n = el; n; n = n.parentElement)\n"
    "    if (n.draggable) return {ok: true, nativeDrag: true};\n";

std::string NativeDragAtPoint(Point point) {
  return "(() => {\n  const el = document.elementFromPoint(" +
         base::NumberToString(point.x) + ", " + base::NumberToString(point.y) +
         ");\n  if (!el) return {ok: false, reason:\n"
         "      \"the point is outside the viewport\"};\n" +
         kNativeDragCheck + "  return {ok: true};\n})()";
}

constexpr char kViewportCentre[] =
    "(() => ({ok: true, x: window.innerWidth / 2,"
    " y: window.innerHeight / 2}))()";

constexpr char kScrollIntoViewBody[] =
    "  el.scrollIntoView({block: 'center', inline: 'nearest'});\n"
    "  return {ok: true};\n";

constexpr char kRevealBody[] =
    "  el.scrollIntoView({block: 'nearest', inline: 'nearest'});\n"
    "  return {ok: true};\n";

// Reads the state of a checkbox, radio button or ARIA switch.
constexpr char kCheckStateBody[] =
    "  const role = (el.getAttribute('role') || '').toLowerCase();\n"
    "  const native = el.tagName === 'INPUT' &&\n"
    "      (el.type === 'checkbox' || el.type === 'radio');\n"
    "  if (!native && !['checkbox', 'radio', 'switch', 'menuitemcheckbox',\n"
    "                   'menuitemradio'].includes(role))\n"
    "    return {ok: false, reason:\n"
    "        \"the target is not a checkbox, radio button or switch\"};\n"
    "  if (el.disabled || el.getAttribute('aria-disabled') === 'true')\n"
    "    return {ok: false, reason: \"the target is disabled\"};\n"
    "  return {ok: true,\n"
    "      checked: native ? el.checked\n"
    "                      : el.getAttribute('aria-checked') === 'true',\n"
    "      radio: native ? el.type === 'radio' : role.endsWith('radio')};\n";

// A native control that is visually hidden behind a styled label is toggled
// through its label, as a person would; the page then sees a click event.
constexpr char kCheckClickBody[] =
    "  const box = el.getBoundingClientRect();\n"
    "  if (box.width > 0 && box.height > 0) return {ok: true, pointer: true};\n"
    "  const label = el.labels && el.labels.length ? el.labels[0] : null;\n"
    "  if (!label) return {ok: false, reason:\n"
    "      \"the target has no visible box and no label\"};\n"
    "  label.click();\n"
    "  return {ok: true, pointer: false};\n";

std::string SelectBody(std::string_view match) {
  return std::string(
             "  if (el.tagName !== 'SELECT')\n"
             "    return {ok: false, reason: \"the target is not a <select>;"
             " open custom lists with page.click\"};\n"
             "  if (el.disabled)\n"
             "    return {ok: false, reason: \"the select is disabled\"};\n"
             "  const options = Array.from(el.options);\n") +
         std::string(match) +
         "  if (index < 0 || index >= options.length)\n"
         "    return {ok: false, notFound: true,\n"
         "        reason: \"no option matches\"};\n"
         "  if (options[index].disabled)\n"
         "    return {ok: false, reason: \"the option is disabled\"};\n"
         "  const changed = !options[index].selected ||\n"
         "      (el.multiple && el.selectedOptions.length !== 1);\n"
         "  options.forEach((o, i) => { o.selected = i === index; });\n"
         "  if (changed) {\n"
         "    el.dispatchEvent(new Event('input', {bubbles: true}));\n"
         "    el.dispatchEvent(new Event('change', {bubbles: true}));\n"
         "  }\n"
         "  return {ok: true, value: options[index].value, changed: changed};\n";
}

// --- Steps --------------------------------------------------------------------

base::DictValue MouseEvent(std::string_view type,
                           Point point,
                           std::string_view button,
                           int buttons) {
  base::DictValue command;
  command.Set("type", type);
  command.Set("x", point.x);
  command.Set("y", point.y);
  command.Set("button", button);
  command.Set("buttons", buttons);
  if (type == "mousePressed" || type == "mouseReleased") {
    command.Set("clickCount", 1);
  }
  command.Set("pointerType", "mouse");
  return command;
}

// Sends the queued mouse events in order, then continues with `then`.
void RunEvents(StatePtr state, StateNext then) {
  if (state->next_event >= state->events.size()) {
    std::move(then).Run(std::move(state));
    return;
  }
  base::DictValue command = std::move(state->events[state->next_event++]);
  PageSession* session = state->session.get();
  session->Run(
      "Input.dispatchMouseEvent", std::move(command), kInputBudget,
      base::BindOnce(
          [](StatePtr state, StateNext then, PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              return Finish(std::move(state),
                            FailedOutcome(outcome, "the pointer event failed"));
            }
            RunEvents(std::move(state), std::move(then));
          },
          state, std::move(then)));
}

void FinishOk(StatePtr state) {
  Finish(std::move(state), OkResult());
}

// Resolves a referenced node: runs `body` on it, then takes its centre in
// main-frame viewport coordinates. A point target needs no page round trip.
void ResolvePoint(StatePtr state,
                  const Target& target,
                  std::string body,
                  PointNext next) {
  if (target.point) {
    std::move(next).Run(std::move(state), *target.point);
    return;
  }
  const int node = *target.ref;
  PageSession* session = state->session.get();
  CallOnRef(
      session, node, RefFunction(body),
      base::BindOnce(
          [](StatePtr state, int node, PointNext next,
             PageSession::Outcome outcome) {
            std::optional<base::DictValue> answer =
                ResolveLookup(state, std::move(outcome));
            if (!answer) {
              return;
            }
            if (answer->FindBool("nativeDrag").value_or(false)) {
              return Finish(
                  std::move(state),
                  ControlResult::Error(
                      "unsupported",
                      "the source starts a native drag-and-drop session, "
                      "which the control surface cannot drive"));
            }
            PageSession* session = state->session.get();
            RefCenter(session, node,
                      base::BindOnce(
                          [](StatePtr state, PointNext next,
                             input::PointAnswer point) {
                            if (!point.point) {
                              return Finish(std::move(state),
                                            std::move(point.error));
                            }
                            std::move(next).Run(
                                std::move(state),
                                Point{point.point->first,
                                      point.point->second});
                          },
                          state, std::move(next)));
          },
          state, node, std::move(next)));
}

// Evaluates a main-frame expression answering {ok, x?, y?, nativeDrag?}.
void EvaluateThen(StatePtr state,
                  std::string expression,
                  base::OnceCallback<void(StatePtr, base::DictValue)> next) {
  PageSession* session = state->session.get();
  session->Run(
      "Runtime.evaluate", LookupCommand(std::move(expression)), kInputBudget,
      base::BindOnce(
          [](StatePtr state,
             base::OnceCallback<void(StatePtr, base::DictValue)> next,
             PageSession::Outcome outcome) {
            std::optional<base::DictValue> answer =
                ResolveLookup(state, std::move(outcome));
            if (answer) {
              std::move(next).Run(std::move(state), std::move(*answer));
            }
          },
          state, std::move(next)));
}

// --- page.check ----------------------------------------------------------------

void ReadCheckState(StatePtr state,
                    int node,
                    base::OnceCallback<void(StatePtr, bool, bool)> next) {
  PageSession* session = state->session.get();
  CallOnRef(session, node, RefFunction(kCheckStateBody),
            base::BindOnce(
                [](StatePtr state,
                   base::OnceCallback<void(StatePtr, bool, bool)> next,
                   PageSession::Outcome outcome) {
                  std::optional<base::DictValue> answer =
                      ResolveLookup(state, std::move(outcome));
                  if (!answer) {
                    return;
                  }
                  std::move(next).Run(
                      std::move(state),
                      answer->FindBool("checked").value_or(false),
                      answer->FindBool("radio").value_or(false));
                },
                state, std::move(next)));
}

void FinishCheck(StatePtr state, bool changed) {
  base::DictValue result;
  result.Set("ok", true);
  result.Set("changed", changed);
  Finish(std::move(state), ControlResult::Success(std::move(result)));
}

// After the click the state is read again: a page that swallowed the click
// must not be reported as changed.
void VerifyCheck(int node, StatePtr state) {
  ReadCheckState(
      std::move(state), node,
      base::BindOnce([](StatePtr state, bool checked, bool) {
        if (checked != state->want_checked) {
          return Finish(std::move(state),
                        ControlResult::Error(
                            "job_failed",
                            "the element did not change its checked state"));
        }
        FinishCheck(std::move(state), true);
      }));
}

void ToggleCheck(StatePtr state, int node) {
  PageSession* session = state->session.get();
  CallOnRef(
      session, node, RefFunction(kCheckClickBody),
      base::BindOnce(
          [](StatePtr state, int node, PageSession::Outcome outcome) {
            std::optional<base::DictValue> answer =
                ResolveLookup(state, std::move(outcome));
            if (!answer) {
              return;
            }
            if (!answer->FindBool("pointer").value_or(false)) {
              return VerifyCheck(node, std::move(state));
            }
            Target target;
            target.ref = node;
            ResolvePoint(
                std::move(state), target, input::ClickTargetBody(),
                base::BindOnce(
                    [](int node, StatePtr state, Point point) {
                      state->events.push_back(
                          MouseEvent("mousePressed", point, "left", 1));
                      state->events.push_back(
                          MouseEvent("mouseReleased", point, "left", 0));
                      RunEvents(std::move(state),
                                base::BindOnce(&VerifyCheck, node));
                    },
                    node));
          },
          state, node));
}

}  // namespace

void Hover(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }
  Target target;
  if (!ReadTargetOrFail(params, "ref", "x", "y", &target, done)) {
    return;
  }
  if (!target.present()) {
    return Fail(std::move(done), "invalid_params", "ref or x/y is required");
  }
  StatePtr state = StartOrFail(contents, done);
  if (!state) {
    return;
  }
  ResolvePoint(std::move(state), target, input::ClickTargetBody(),
               base::BindOnce([](StatePtr state, Point point) {
                 state->events.push_back(
                     MouseEvent("mouseMoved", point, "none", 0));
                 RunEvents(std::move(state), base::BindOnce(&FinishOk));
               }));
}

void Drag(content::WebContents* contents,
          const ControlParams& params,
          DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }
  Target from;
  Target to;
  if (!ReadTargetOrFail(params, "fromRef", "fromX", "fromY", &from, done) ||
      !ReadTargetOrFail(params, "toRef", "toX", "toY", &to, done)) {
    return;
  }
  if (!from.present() || !to.present()) {
    return Fail(std::move(done), "invalid_params",
                "a source (fromRef or fromX/fromY) and a destination (toRef "
                "or toX/toY) are required");
  }
  int steps = kDefaultDragSteps;
  if (params.contains("steps")) {
    const std::optional<int> value = params.FindInt("steps");
    if (!value || *value < 1 || *value > kMaxDragSteps) {
      return Fail(std::move(done), "invalid_params",
                  "steps must be an integer from 1 to 50");
    }
    steps = *value;
  }
  StatePtr state = StartOrFail(contents, done);
  if (!state) {
    return;
  }
  // Source first (scrolled into view), then the destination as it stands.
  auto with_destination = base::BindOnce(
      [](int steps, Point start, StatePtr state, Point end) {
        state->events.push_back(MouseEvent("mouseMoved", start, "none", 0));
        state->events.push_back(MouseEvent("mousePressed", start, "left", 1));
        for (int step = 1; step <= steps; ++step) {
          const double t = static_cast<double>(step) / steps;
          state->events.push_back(MouseEvent(
              "mouseMoved",
              Point{start.x + (end.x - start.x) * t,
                    start.y + (end.y - start.y) * t},
              "left", 1));
        }
        state->events.push_back(MouseEvent("mouseReleased", end, "left", 0));
        RunEvents(std::move(state), base::BindOnce(&FinishOk));
      },
      steps);
  auto with_source = base::BindOnce(
      [](Target to, decltype(with_destination) with_destination,
         StatePtr state, Point start) {
        ResolvePoint(std::move(state), to, VisibleTargetBody(),
                     base::BindOnce(std::move(with_destination), start));
      },
      to, std::move(with_destination));
  if (from.ref) {
    ResolvePoint(std::move(state), from,
                 std::string(kNativeDragCheck) + input::ClickTargetBody(),
                 std::move(with_source));
    return;
  }
  // A point source: the element under it decides whether a native drag
  // would start.
  const Point start = *from.point;
  EvaluateThen(
      std::move(state), NativeDragAtPoint(start),
      base::BindOnce(
          [](Point start, decltype(with_source) with_source, StatePtr state,
             base::DictValue answer) {
            if (answer.FindBool("nativeDrag").value_or(false)) {
              return Finish(
                  std::move(state),
                  ControlResult::Error(
                      "unsupported",
                      "the source starts a native drag-and-drop session, "
                      "which the control surface cannot drive"));
            }
            std::move(with_source).Run(std::move(state), start);
          },
          start, std::move(with_source)));
}

void Scroll(content::WebContents* contents,
            const ControlParams& params,
            DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }
  Target target;
  if (!ReadTargetOrFail(params, "ref", "x", "y", &target, done)) {
    return;
  }
  const bool has_delta =
      params.contains("deltaX") || params.contains("deltaY");
  Point delta;
  for (const char* key : {"deltaX", "deltaY"}) {
    if (!params.contains(key)) {
      continue;
    }
    const std::optional<double> value = params.FindDouble(key);
    if (!value || !std::isfinite(*value) ||
        std::fabs(*value) > kMaxScrollDelta) {
      return Fail(std::move(done), "invalid_params",
                  std::string(key) + " must be a number from -100000 to "
                                     "100000");
    }
    (std::string_view(key) == "deltaX" ? delta.x : delta.y) = *value;
  }
  if (!has_delta && !target.ref) {
    return Fail(std::move(done), "invalid_params",
                "ref (scroll into view) or deltaX/deltaY is required");
  }
  StatePtr state = StartOrFail(contents, done);
  if (!state) {
    return;
  }
  if (!has_delta) {
    PageSession* session = state->session.get();
    CallOnRef(session, *target.ref, RefFunction(kScrollIntoViewBody),
              base::BindOnce(
                  [](StatePtr state, PageSession::Outcome outcome) {
                    if (ResolveLookup(state, std::move(outcome))) {
                      FinishOk(std::move(state));
                    }
                  },
                  state));
    return;
  }
  auto wheel = base::BindOnce(
      [](Point delta, StatePtr state, Point point) {
        base::DictValue event = MouseEvent("mouseWheel", point, "none", 0);
        event.Set("deltaX", delta.x);
        event.Set("deltaY", delta.y);
        state->events.push_back(std::move(event));
        RunEvents(std::move(state), base::BindOnce(&FinishOk));
      },
      delta);
  if (target.present()) {
    ResolvePoint(std::move(state), target, kRevealBody, std::move(wheel));
    return;
  }
  EvaluateThen(std::move(state), kViewportCentre,
               base::BindOnce(
                   [](decltype(wheel) wheel, StatePtr state,
                      base::DictValue answer) {
                     const Point centre{answer.FindDouble("x").value_or(0.0),
                                        answer.FindDouble("y").value_or(0.0)};
                     std::move(wheel).Run(std::move(state), centre);
                   },
                   std::move(wheel)));
}

void Check(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }
  bool bad_ref = false;
  const std::optional<int> ref = ReadRefOrFail(params, "ref", done, &bad_ref);
  if (bad_ref) {
    return;
  }
  if (!ref) {
    return Fail(std::move(done), "invalid_params", "ref is required");
  }
  bool want = true;
  if (params.contains("checked")) {
    const std::optional<bool> value = params.FindBool("checked");
    if (!value) {
      return Fail(std::move(done), "invalid_params",
                  "checked must be a boolean");
    }
    want = *value;
  }
  StatePtr state = StartOrFail(contents, done);
  if (!state) {
    return;
  }
  state->want_checked = want;
  const int node = *ref;
  ReadCheckState(
      std::move(state), node,
      base::BindOnce(
          [](int node, StatePtr state, bool checked, bool radio) {
            if (checked == state->want_checked) {
              return FinishCheck(std::move(state), false);
            }
            if (radio && !state->want_checked) {
              return Finish(std::move(state),
                            ControlResult::Error(
                                "invalid_params",
                                "a radio button cannot be cleared; check "
                                "another one of its group"));
            }
            ToggleCheck(std::move(state), node);
          },
          node));
}

void Select(content::WebContents* contents,
            const ControlParams& params,
            DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }
  bool bad_ref = false;
  const std::optional<int> ref = ReadRefOrFail(params, "ref", done, &bad_ref);
  if (bad_ref) {
    return;
  }
  if (!ref) {
    return Fail(std::move(done), "invalid_params", "ref is required");
  }
  const int given = (params.contains("value") ? 1 : 0) +
                    (params.contains("label") ? 1 : 0) +
                    (params.contains("index") ? 1 : 0);
  if (given != 1) {
    return Fail(std::move(done), "invalid_params",
                "exactly one of value, label and index is required");
  }
  std::string match;
  if (params.contains("index")) {
    const std::optional<int> index = params.FindInt("index");
    if (!index || *index < 0 || *index > kMaxOptionIndex) {
      return Fail(std::move(done), "invalid_params",
                  "index must be a non-negative integer");
    }
    match = "  const index = " + base::NumberToString(*index) + ";\n";
  } else {
    const bool by_value = params.contains("value");
    const std::string* wanted = params.FindString(by_value ? "value" : "label");
    // An option value may be empty; only its length is bounded.
    if (!wanted || wanted->size() > kMaxOptionTextBytes) {
      return Fail(std::move(done), "invalid_params",
                  std::string(by_value ? "value" : "label") +
                      " must be a string of at most 2048 bytes");
    }
    match = "  const wanted = " + JsStringLiteral(*wanted) + ";\n" +
            (by_value ? "  const index = options.findIndex(o => o.value === "
                        "wanted);\n"
                      : "  const index = options.findIndex(o => o.label === "
                        "wanted || o.text.trim() === wanted);\n");
  }
  StatePtr state = StartOrFail(contents, done);
  if (!state) {
    return;
  }
  PageSession* session = state->session.get();
  CallOnRef(session, *ref, RefFunction(SelectBody(match)),
            base::BindOnce(
                [](StatePtr state, PageSession::Outcome outcome) {
                  std::optional<base::DictValue> answer =
                      ResolveLookup(state, std::move(outcome));
                  if (!answer) {
                    return;
                  }
                  base::DictValue result;
                  result.Set("ok", true);
                  if (const std::string* value = answer->FindString("value")) {
                    result.Set("value", *value);
                  }
                  result.Set("changed",
                             answer->FindBool("changed").value_or(false));
                  Finish(std::move(state),
                         ControlResult::Success(std::move(result)));
                },
                state));
}

}  // namespace ahoi::control
