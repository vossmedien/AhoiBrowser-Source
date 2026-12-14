// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_input_support.h"

#include <cmath>
#include <string>
#include <utility>

#include "ahoi/browser/control/handlers/page_snapshot.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control::input {

void Fail(DeferredCompletion done, std::string_view code, std::string message) {
  std::move(done).Run(
      ControlResult::Error(std::string(code), std::move(message)));
}

bool ReadStringOrFail(const ControlParams& params,
                      std::string_view key,
                      size_t max_bytes,
                      std::string* out,
                      DeferredCompletion& done) {
  const std::string* value = params.FindString(key);
  if (!value || value->empty()) {
    Fail(std::move(done), "invalid_params",
         std::string(key) + " must be a non-empty string");
    return false;
  }
  if (value->size() > max_bytes) {
    Fail(std::move(done), "invalid_params",
         std::string(key) + " exceeds " + base::NumberToString(max_bytes) +
             " bytes");
    return false;
  }
  *out = *value;
  return true;
}

bool RejectUrlOrFail(const content::WebContents& contents,
                     DeferredCompletion& done) {
  if (contents.GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  Fail(std::move(done), "unsupported", "only http(s) pages can be inspected");
  return true;
}

std::unique_ptr<PageSession> AttachOrFail(content::WebContents* contents,
                                          DeferredCompletion& done) {
  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return nullptr;
  }
  return std::move(attach.session);
}

ControlResult OkResult() {
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

base::DictValue LookupCommand(std::string expression) {
  base::DictValue command;
  command.Set("expression", std::move(expression));
  command.Set("silent", true);
  command.Set("includeCommandLineAPI", false);
  command.Set("userGesture", false);
  command.Set("returnByValue", true);
  command.Set("awaitPromise", false);
  return command;
}

LookupAnswer ParseLookup(PageSession::Outcome outcome) {
  LookupAnswer answer;
  if (outcome.status != PageSession::Status::kOk) {
    answer.error = FailedOutcome(outcome, "the page did not answer the lookup");
    return answer;
  }
  if (const base::DictValue* exception =
          outcome.value.FindDict("exceptionDetails")) {
    const std::string message = ExceptionMessage(*exception);
    answer.error = ControlResult::Error(
        "job_failed", message.empty() ? "the page lookup threw" : message);
    return answer;
  }
  const base::DictValue* remote = outcome.value.FindDict("result");
  const base::Value* value = remote ? remote->Find("value") : nullptr;
  if (!value || !value->is_dict()) {
    answer.error =
        ControlResult::Error("job_failed", "the page returned no lookup result");
    return answer;
  }
  base::DictValue result = value->GetDict().Clone();
  if (result.FindBool("ok").value_or(false)) {
    answer.value = std::move(result);
    return answer;
  }
  const std::string* reason = result.FindString("reason");
  answer.error = ControlResult::Error(
      result.FindBool("notFound").value_or(false) ? "not_found" : "job_failed",
      reason && !reason->empty() ? *reason
                                 : "the page could not resolve the target");
  return answer;
}

std::string SelectorLookup(std::string_view selector) {
  return "  const el = document.querySelector(" + JsStringLiteral(selector) +
         ");\n"
         "  if (!el) return {ok: false, notFound: true,\n"
         "      reason: \"no element matches the selector\"};\n";
}

// `elementFromPoint` proves the centre hits the target, not an overlay. It is
// asked of the target's own document, so a node inside a subframe is checked
// in that frame's coordinates.
std::string ClickTargetBody() {
  return "  el.scrollIntoView({block: 'center', inline: 'center'});\n"
         "  const box = el.getBoundingClientRect();\n"
         "  if (!box || box.width <= 0 || box.height <= 0)\n"
         "    return {ok: false, reason: \"the target has no visible box\"};\n"
         "  const x = box.left + box.width / 2;\n"
         "  const y = box.top + box.height / 2;\n"
         "  const hit = el.ownerDocument.elementFromPoint(x, y);\n"
         "  if (!hit)\n"
         "    return {ok: false,\n"
         "        reason: \"the target point is outside the viewport\"};\n"
         "  if (hit !== el && !el.contains(hit))\n"
         "    return {ok: false,\n"
         "        reason: \"another element covers the target point\"};\n"
         "  return {ok: true, x: x, y: y};\n";
}

// `Input.insertText` inserts into the focused element, so the target is
// focused first and `clear` selects the current content, which the insert
// then replaces: `select()` covers input and textarea, a Range covers
// contenteditable hosts.
std::string FocusBody(bool clear) {
  std::string body =
      "  if (typeof el.focus === 'function') el.focus();\n"
      "  if (el.ownerDocument.activeElement !== el)\n"
      "    return {ok: false,\n"
      "        reason: \"the target cannot take focus\"};\n";
  if (clear) {
    body +=
        "  if (typeof el.select === 'function') {\n"
        "    el.select();\n"
        "  } else if (el.isContentEditable) {\n"
        "    const range = el.ownerDocument.createRange();\n"
        "    range.selectNodeContents(el);\n"
        "    const selection = el.ownerDocument.getSelection();\n"
        "    selection.removeAllRanges();\n"
        "    selection.addRange(range);\n"
        "  } else if ('value' in el) {\n"
        "    el.value = '';\n"
        "    el.dispatchEvent(new Event('input', {bubbles: true}));\n"
        "  } else {\n"
        "    el.textContent = '';\n"
        "  }\n";
  }
  return body + "  return {ok: true};\n";
}

std::string ClickTargetExpression(std::string_view selector,
                                  std::string_view text) {
  std::string lookup;
  if (!selector.empty()) {
    lookup = SelectorLookup(selector);
  } else {
    // The innermost visible element containing the text is the one a reader
    // would point at, so a hidden duplicate earlier in the DOM cannot win.
    lookup = "  const wanted = " + JsStringLiteral(text) +
             ";\n  let el = null;\n"
             "  for (const candidate of document.body\n"
             "           ? document.body.querySelectorAll('*') : []) {\n"
             "    if (candidate.getClientRects().length === 0) continue;\n"
             "    const content = candidate.textContent;\n"
             "    if (!content || !content.includes(wanted)) continue;\n"
             "    if (!el || el.contains(candidate)) el = candidate;\n"
             "  }\n"
             "  if (!el) return {ok: false, notFound: true,\n"
             "      reason: \"no visible element contains the text\"};\n";
  }
  return "(() => {\n" + lookup + ClickTargetBody() + "})()";
}

std::string FocusExpression(std::string_view selector, bool clear) {
  if (!selector.empty()) {
    return "(() => {\n" + SelectorLookup(selector) + FocusBody(clear) + "})()";
  }
  // Without a target the focused element stays the target; only `clear`
  // needs the page then.
  return "(() => {\n"
         "  const el = document.activeElement;\n"
         "  if (!el || el === document.body ||\n"
         "      el === document.documentElement)\n"
         "    return {ok: false, notFound: true,\n"
         "        reason: \"no element has focus to type into\"};\n" +
         FocusBody(clear) + "})()";
}

std::string RefFunction(std::string_view body) {
  return "function () {\n"
         "  const el = this && this.nodeType === 1 ? this\n"
         "      : (this ? this.parentElement : null);\n"
         "  if (!el || !el.isConnected) return {ok: false, notFound: true,\n"
         "      reason: \"the reference no longer names an element\"};\n" +
         std::string(body) + "}";
}

std::optional<int> ReadRefOrFail(const ControlParams& params,
                                 std::string_view key,
                                 DeferredCompletion& done,
                                 bool* failed) {
  *failed = false;
  if (!params.contains(key)) {
    return std::nullopt;
  }
  const std::string* ref = params.FindString(key);
  std::optional<int> node = ref ? ParseRef(*ref) : std::nullopt;
  if (!node) {
    *failed = true;
    Fail(std::move(done), "invalid_params",
         std::string(key) + " must be a reference like \"e12\" from "
                            "page.snapshot");
  }
  return node;
}

void CallOnRef(PageSession* session,
               int backend_node_id,
               std::string function_declaration,
               base::OnceCallback<void(PageSession::Outcome)> done) {
  base::DictValue resolve;
  resolve.Set("backendNodeId", backend_node_id);
  session->Run(
      "DOM.resolveNode", std::move(resolve), kInputBudget,
      base::BindOnce(
          [](PageSession* session, std::string function_declaration,
             base::OnceCallback<void(PageSession::Outcome)> done,
             PageSession::Outcome outcome) {
            const base::DictValue* object =
                outcome.status == PageSession::Status::kOk
                    ? outcome.value.FindDict("object")
                    : nullptr;
            const std::string* object_id =
                object ? object->FindString("objectId") : nullptr;
            if (!object_id) {
              // Report like a lookup that found nothing, so the caller
              // answers `not_found` for a stale reference.
              PageSession::Outcome missing;
              missing.status = PageSession::Status::kOk;
              base::DictValue value;
              value.Set("ok", false);
              value.Set("notFound", true);
              value.Set("reason",
                        "the reference is stale; take a new page.snapshot");
              base::DictValue remote;
              remote.Set("value", std::move(value));
              missing.value.Set("result", std::move(remote));
              std::move(done).Run(std::move(missing));
              return;
            }
            base::DictValue call;
            call.Set("objectId", *object_id);
            call.Set("functionDeclaration", std::move(function_declaration));
            call.Set("returnByValue", true);
            call.Set("awaitPromise", false);
            call.Set("silent", true);
            call.Set("userGesture", false);
            session->Run("Runtime.callFunctionOn", std::move(call),
                         kInputBudget, std::move(done));
          },
          session, std::move(function_declaration), std::move(done)));
}

void RefCenter(PageSession* session,
               int backend_node_id,
               base::OnceCallback<void(PointAnswer)> done) {
  base::DictValue command;
  command.Set("backendNodeId", backend_node_id);
  session->Run(
      "DOM.getContentQuads", std::move(command), kInputBudget,
      base::BindOnce(
          [](base::OnceCallback<void(PointAnswer)> done,
             PageSession::Outcome outcome) {
            PointAnswer answer;
            const base::ListValue* quads =
                outcome.status == PageSession::Status::kOk
                    ? outcome.value.FindList("quads")
                    : nullptr;
            const base::ListValue* quad =
                quads && !quads->empty() ? (*quads)[0].GetIfList() : nullptr;
            if (!quad || quad->size() != 8) {
              answer.error = ControlResult::Error(
                  "job_failed", "the referenced element has no visible box");
              std::move(done).Run(std::move(answer));
              return;
            }
            double x = 0.0;
            double y = 0.0;
            for (size_t i = 0; i < 8; ++i) {
              const std::optional<double> coordinate = (*quad)[i].GetIfDouble();
              if (!coordinate || !std::isfinite(*coordinate)) {
                answer.error = ControlResult::Error(
                    "job_failed", "the page returned no clickable point");
                std::move(done).Run(std::move(answer));
                return;
              }
              (i % 2 == 0 ? x : y) += *coordinate / 4.0;
            }
            answer.point = std::make_pair(x, y);
            std::move(done).Run(std::move(answer));
          },
          std::move(done)));
}

}  // namespace ahoi::control::input
