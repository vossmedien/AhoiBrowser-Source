// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_input_actions.h"
#include "ahoi/browser/control/handlers/page_input_support.h"
#include "ahoi/browser/control/handlers/page_session.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

using input::AttachOrFail;
using input::ClickTargetBody;
using input::ClickTargetExpression;
using input::Fail;
using input::Finish;
using input::FocusBody;
using input::FocusExpression;
using input::kInputBudget;
using input::LookupCommand;
using input::OkResult;
using input::ReadRefOrFail;
using input::ReadStringOrFail;
using input::RejectUrlOrFail;
using input::ResolveLookup;

// Bounds mirror `page.wait_for` (2048 bytes for a selector or search text) and
// `page.evaluate` (1 MiB for caller-supplied text). A typed text has to stay
// well below the 4 MiB ACP message cap after JSON escaping.
constexpr size_t kMaxSelectorBytes = 2048;
constexpr size_t kMaxSearchTextBytes = 2048;
constexpr size_t kMaxTypedTextBytes = 1024 * 1024;
constexpr size_t kMaxKeyBytes = 64;

// CDP modifier bit field for `Input.*`: Alt=1, Ctrl=2, Meta/Command=4, Shift=8.
constexpr int kModifierAlt = 1;
constexpr int kModifierCtrl = 2;
constexpr int kModifierMeta = 4;
constexpr int kModifierShift = 8;
// Ctrl, Meta and Alt turn a key press into a shortcut that produces no
// character; only Shift still types.
constexpr int kShortcutModifiers = kModifierAlt | kModifierCtrl | kModifierMeta;

// --- page.click ------------------------------------------------------------

// Keeps the session and completion alive across every step of a click.
struct ClickState {
  std::unique_ptr<PageSession> session;
  DeferredCompletion done;
  double x = 0.0;
  double y = 0.0;
  std::string button = "left";
  int buttons = 1;
  int click_count = 1;
  int next_click = 1;
};

void DispatchMouseStep(std::shared_ptr<ClickState> state, bool pressed);

// One press or release. A click is `clickCount` press/release pairs because the
// renderer only counts a double or triple click when the pairs carry
// `clickCount` 1, 2, 3 in order.
void DispatchMouseStep(std::shared_ptr<ClickState> state, bool pressed) {
  base::DictValue command;
  command.Set("type", pressed ? "mousePressed" : "mouseReleased");
  command.Set("x", state->x);
  command.Set("y", state->y);
  command.Set("button", state->button);
  // `buttons` is the mask held during the event: the pressed button on press,
  // nothing once the release has been delivered.
  command.Set("buttons", pressed ? state->buttons : 0);
  command.Set("clickCount", state->next_click);
  command.Set("pointerType", "mouse");
  state->session->Run(
      "Input.dispatchMouseEvent", std::move(command), kInputBudget,
      base::BindOnce(
          [](std::shared_ptr<ClickState> state, bool pressed,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              return Finish(std::move(state),
                            FailedOutcome(outcome, "the click failed"));
            }
            if (pressed) {
              return DispatchMouseStep(std::move(state), false);
            }
            if (state->next_click >= state->click_count) {
              return Finish(std::move(state), OkResult());
            }
            ++state->next_click;
            DispatchMouseStep(std::move(state), true);
          },
          state, pressed));
}

// A referenced node may sit in a subframe, so its point comes from
// DOM.getContentQuads (main-frame viewport) after the page-side check.
void ClickRef(std::shared_ptr<ClickState> state, int node) {
  PageSession* session = state->session.get();
  input::CallOnRef(
      session, node, input::RefFunction(ClickTargetBody()),
      base::BindOnce(
          [](std::shared_ptr<ClickState> state, int node,
             PageSession::Outcome outcome) {
            if (!ResolveLookup(state, std::move(outcome))) {
              return;
            }
            PageSession* session = state->session.get();
            input::RefCenter(
                session, node,
                base::BindOnce(
                    [](std::shared_ptr<ClickState> state,
                       input::PointAnswer answer) {
                      if (!answer.point) {
                        return Finish(std::move(state),
                                      std::move(answer.error));
                      }
                      state->x = answer.point->first;
                      state->y = answer.point->second;
                      DispatchMouseStep(std::move(state), true);
                    },
                    state));
          },
          state, node));
}

// --- page.type -------------------------------------------------------------

// `Input.insertText`: one editing action, layout-independent, full Unicode.
struct TypeState {
  std::unique_ptr<PageSession> session;
  DeferredCompletion done;
  std::string text;
  bool clear = false;
};

void InsertTypedText(std::shared_ptr<TypeState> state) {
  if (state->text.empty() && !state->clear) {
    Finish(std::move(state), OkResult());
    return;
  }
  if (state->text.empty()) {
    // `clear` selects the current content and expects the insert to replace it.
    // With an empty replacement the selection has to be deleted explicitly,
    // otherwise the call would report success and change nothing.
    state->session->Run(
        "Runtime.evaluate",
        LookupCommand("document.execCommand('delete')"), kInputBudget,
        base::BindOnce(
            [](std::shared_ptr<TypeState> state, PageSession::Outcome outcome) {
              if (outcome.status != PageSession::Status::kOk) {
                return Finish(std::move(state),
                              FailedOutcome(outcome, "clearing the field failed"));
              }
              Finish(std::move(state), OkResult());
            },
            state));
    return;
  }
  base::DictValue command;
  command.Set("text", state->text);
  state->session->Run(
      "Input.insertText", std::move(command), kInputBudget,
      base::BindOnce(
          [](std::shared_ptr<TypeState> state, PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              return Finish(std::move(state),
                            FailedOutcome(outcome, "typing the text failed"));
            }
            Finish(std::move(state), OkResult());
          },
          state));
}

// --- page.key --------------------------------------------------------------

struct NamedKey {
  std::string_view name;
  std::string_view code;
  int virtual_key_code;
  std::string_view text;
};

// Editing/navigation keys act through Blink's key-code default, so they carry
// no text (`rawKeyDown`); Enter and Space are the exceptions.
constexpr NamedKey kNamedKeys[] = {
    {"Backspace", "Backspace", 8, ""},  {"Tab", "Tab", 9, ""},
    {"Enter", "Enter", 13, "\r"},       {"Escape", "Escape", 27, ""},
    {"Space", "Space", 32, " "},        {"PageUp", "PageUp", 33, ""},
    {"PageDown", "PageDown", 34, ""},   {"End", "End", 35, ""},
    {"Home", "Home", 36, ""},           {"ArrowLeft", "ArrowLeft", 37, ""},
    {"ArrowUp", "ArrowUp", 38, ""},     {"ArrowRight", "ArrowRight", 39, ""},
    {"ArrowDown", "ArrowDown", 40, ""}, {"Insert", "Insert", 45, ""},
    {"Delete", "Delete", 46, ""},
};

struct PrintableKey {
  char plain;
  char shifted;
  std::string_view code;
  int virtual_key_code;
};

// US punctuation; an unlisted character is still sent as a text-only keyDown.
constexpr PrintableKey kPrintableKeys[] = {
    {'-', '_', "Minus", 189},      {'=', '+', "Equal", 187},
    {'[', '{', "BracketLeft", 219}, {']', '}', "BracketRight", 221},
    {'\\', '|', "Backslash", 220}, {';', ':', "Semicolon", 186},
    {'\'', '"', "Quote", 222},     {',', '<', "Comma", 188},
    {'.', '>', "Period", 190},     {'/', '?', "Slash", 191},
    {'`', '~', "Backquote", 192},
};

constexpr struct {
  std::string_view name;
  int bit;
} kModifiers[] = {
    {"alt", kModifierAlt},
    {"ctrl", kModifierCtrl},
    {"meta", kModifierMeta},
    {"shift", kModifierShift},
};

}  // namespace

std::optional<KeyStroke> ResolveKey(std::string_view key,
                                    bool shift,
                                    bool shortcut) {
  for (const NamedKey& named : kNamedKeys) {
    if (named.name == key) {
      return KeyStroke{std::string(named.name), std::string(named.code),
                       named.virtual_key_code, std::string(named.text)};
    }
  }
  // F1 .. F12 are the only named keys with a numeric suffix.
  if (key.size() >= 2 && key.size() <= 3 && key.front() == 'F') {
    int number = 0;
    for (char digit : key.substr(1)) {
      number = digit >= '0' && digit <= '9' ? number * 10 + (digit - '0') : 0;
    }
    if (number >= 1 && number <= 12) {
      const std::string name = "F" + base::NumberToString(number);
      return KeyStroke{name, name, 111 + number, std::string()};
    }
  }
  if (key.empty()) {
    return std::nullopt;
  }
  // A non-ASCII character has no US key code, but a `keyDown` carrying `text`
  // still produces it, so it stays a key press instead of a text insert.
  if (static_cast<unsigned char>(key.front()) >= 0x80) {
    return KeyStroke{std::string(key), std::string(), 0, std::string(key)};
  }
  if (key.size() != 1) {
    return std::nullopt;
  }
  const char plain =
      shortcut ? base::ToLowerASCII(key.front()) : key.front();
  if (plain == ' ') {
    return KeyStroke{"Space", "Space", 32, " "};
  }
  if (plain >= 'a' && plain <= 'z') {
    const char upper = static_cast<char>(plain - 'a' + 'A');
    const char produced = shift ? upper : plain;
    return KeyStroke{std::string(1, produced), std::string("Key") + upper,
                     upper, std::string(1, produced)};
  }
  // A character that only exists with Shift stands for itself: the caller asked
  // for that character, so the press carries Shift without being told to.
  if (plain >= 'A' && plain <= 'Z') {
    return KeyStroke{std::string(1, plain), std::string("Key") + plain, plain,
                     std::string(1, plain), /*needs_shift=*/true};
  }
  // Index 0 is the shifted `0`, so the table reads as the digit row.
  static constexpr std::string_view kShiftedDigits = ")!@#$%^&*(";
  if (plain >= '0' && plain <= '9') {
    const char produced =
        shift ? kShiftedDigits[static_cast<size_t>(plain - '0')] : plain;
    return KeyStroke{std::string(1, produced), std::string("Digit") + plain,
                     plain, std::string(1, produced)};
  }
  if (const size_t digit = kShiftedDigits.find(plain);
      digit != std::string_view::npos) {
    const char base = static_cast<char>('0' + digit);
    return KeyStroke{std::string(1, plain), std::string("Digit") + base, base,
                     std::string(1, plain), /*needs_shift=*/true};
  }
  for (const PrintableKey& printable : kPrintableKeys) {
    if (plain == printable.shifted) {
      return KeyStroke{std::string(1, plain), std::string(printable.code),
                       printable.virtual_key_code, std::string(1, plain),
                       /*needs_shift=*/true};
    }
    if (plain == printable.plain) {
      const char produced = shift ? printable.shifted : printable.plain;
      return KeyStroke{std::string(1, produced), std::string(printable.code),
                       printable.virtual_key_code, std::string(1, produced)};
    }
  }
  return std::nullopt;
}

namespace {

struct KeyState {
  std::unique_ptr<PageSession> session;
  DeferredCompletion done;
  KeyStroke stroke;
  int modifiers = 0;
};

void DispatchKeyStep(std::shared_ptr<KeyState> state, bool down);

// One key event. A down step carrying a character is a `keyDown`, which is how
// Blink delivers it; editing keys and shortcuts send `rawKeyDown` so they only
// trigger their default action. The up step closes the press.
void DispatchKeyStep(std::shared_ptr<KeyState> state, bool down) {
  base::DictValue command;
  command.Set("type", !down ? "keyUp"
                            : state->stroke.text.empty() ? "rawKeyDown"
                                                         : "keyDown");
  command.Set("modifiers", state->modifiers);
  command.Set("key", state->stroke.key);
  if (!state->stroke.code.empty()) {
    command.Set("code", state->stroke.code);
  }
  // Blink reads the DOM key code from the Windows virtual key code and falls
  // back to the native one, so both carry the same value here.
  command.Set("windowsVirtualKeyCode", state->stroke.virtual_key_code);
  command.Set("nativeVirtualKeyCode", state->stroke.virtual_key_code);
  if (down && !state->stroke.text.empty()) {
    command.Set("text", state->stroke.text);
  }
  state->session->Run(
      "Input.dispatchKeyEvent", std::move(command), kInputBudget,
      base::BindOnce(
          [](std::shared_ptr<KeyState> state, bool down,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              return Finish(std::move(state),
                            FailedOutcome(outcome, "the key press failed"));
            }
            if (down) {
              return DispatchKeyStep(std::move(state), false);
            }
            Finish(std::move(state), OkResult());
          },
          state, down));
}

}  // namespace

void Click(content::WebContents* contents,
           const ControlParams& params,
           DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }

  const bool has_selector = params.contains("selector");
  const bool has_text = params.contains("text");
  const bool has_ref = params.contains("ref");
  const bool has_x = params.contains("x");
  const bool has_y = params.contains("y");
  if (has_x != has_y) {
    return Fail(std::move(done), "invalid_params",
                "x and y must be set together");
  }
  const int targets = (has_selector ? 1 : 0) + (has_text ? 1 : 0) +
                      (has_ref ? 1 : 0) + (has_x ? 1 : 0);
  if (targets != 1) {
    return Fail(std::move(done), "invalid_params",
                targets == 0
                    ? "one of ref, selector, text and x/y is required"
                    : "only one of ref, selector, text and x/y may be set");
  }
  bool bad_ref = false;
  const std::optional<int> ref = ReadRefOrFail(params, "ref", done, &bad_ref);
  if (bad_ref) {
    return;
  }

  std::string selector;
  std::string text;
  if (has_selector && !ReadStringOrFail(params, "selector", kMaxSelectorBytes,
                                        &selector, done)) {
    return;
  }
  if (has_text &&
      !ReadStringOrFail(params, "text", kMaxSearchTextBytes, &text, done)) {
    return;
  }
  std::array<double, 2> point = {0.0, 0.0};
  if (has_x) {
    // A negative or non-finite coordinate can never hit the page: caller error.
    for (int axis = 0; axis < 2; ++axis) {
      const char* name = axis == 0 ? "x" : "y";
      const std::optional<double> value = params.FindDouble(name);
      if (!value || !std::isfinite(*value) || *value < 0.0) {
        return Fail(std::move(done), "invalid_params",
                    std::string(name) + " must be a non-negative number");
      }
      point.at(static_cast<size_t>(axis)) = *value;
    }
  }
  std::string button = "left";
  int buttons = 1;
  if (params.contains("button")) {
    const std::string* requested = params.FindString("button");
    if (!requested || (*requested != "left" && *requested != "right" &&
                       *requested != "middle")) {
      return Fail(std::move(done), "invalid_params",
                  "button must be \"left\", \"right\" or \"middle\"");
    }
    button = *requested;
    // CDP `buttons` is the pressed-button mask: Left=1, Right=2, Middle=4.
    buttons = button == "left" ? 1 : (button == "right" ? 2 : 4);
  }
  int click_count = 1;
  if (params.contains("clickCount")) {
    const std::optional<int> value = params.FindInt("clickCount");
    if (!value) {
      return Fail(std::move(done), "invalid_params",
                  "clickCount must be an integer");
    }
    click_count = *value;
  }
  if (click_count < 1 || click_count > 3) {
    return Fail(std::move(done), "invalid_params",
                "clickCount must be between 1 and 3");
  }
  if (RejectUrlOrFail(*contents, done)) return;
  std::unique_ptr<PageSession> session = AttachOrFail(contents, done);
  if (!session) return;

  auto state = std::make_shared<ClickState>();
  state->session = std::move(session);
  state->done = std::move(done);
  state->button = button;
  state->buttons = buttons;
  state->click_count = click_count;
  if (has_x) {
    state->x = point.at(0);
    state->y = point.at(1);
    DispatchMouseStep(std::move(state), true);
    return;
  }
  if (ref) {
    ClickRef(std::move(state), *ref);
    return;
  }
  state->session->Run(
      "Runtime.evaluate", LookupCommand(ClickTargetExpression(selector, text)),
      kInputBudget,
      base::BindOnce(
          [](std::shared_ptr<ClickState> state, PageSession::Outcome outcome) {
            std::optional<base::DictValue> answer =
                ResolveLookup(state, std::move(outcome));
            if (!answer) return;
            const std::optional<double> x = answer->FindDouble("x");
            const std::optional<double> y = answer->FindDouble("y");
            if (!x || !y || !std::isfinite(*x) || !std::isfinite(*y)) {
              return Finish(std::move(state),
                            ControlResult::Error(
                                "job_failed",
                                "the page returned no clickable point"));
            }
            state->x = *x;
            state->y = *y;
            DispatchMouseStep(std::move(state), true);
          },
          state));
}

void Type(content::WebContents* contents,
          const ControlParams& params,
          DeferredCompletion done) {
  if (!contents) {
    return Fail(std::move(done), "not_found", "the tab has no page");
  }

  const std::string* text = params.FindString("text");
  if (!text) {
    return Fail(std::move(done), "invalid_params",
                params.contains("text") ? "text must be a string"
                                        : "text is required");
  }
  if (text->size() > kMaxTypedTextBytes) {
    return Fail(std::move(done), "invalid_params",
                "text exceeds 1048576 bytes");
  }
  const bool has_selector = params.contains("selector");
  if (has_selector && params.contains("ref")) {
    return Fail(std::move(done), "invalid_params",
                "only one of ref and selector may be set");
  }
  std::string selector;
  if (has_selector && !ReadStringOrFail(params, "selector", kMaxSelectorBytes,
                                        &selector, done)) {
    return;
  }
  bool bad_ref = false;
  const std::optional<int> ref = ReadRefOrFail(params, "ref", done, &bad_ref);
  if (bad_ref) {
    return;
  }
  bool clear = false;
  if (params.contains("clear")) {
    const std::optional<bool> value = params.FindBool("clear");
    if (!value) {
      return Fail(std::move(done), "invalid_params", "clear must be a boolean");
    }
    clear = *value;
  }
  // An empty text without a target and without `clear` changes nothing, so it
  // needs neither a session nor a renderer round trip.
  if (text->empty() && !has_selector && !ref && !clear) {
    std::move(done).Run(OkResult());
    return;
  }
  if (RejectUrlOrFail(*contents, done)) return;
  std::unique_ptr<PageSession> session = AttachOrFail(contents, done);
  if (!session) return;

  auto state = std::make_shared<TypeState>();
  state->session = std::move(session);
  state->done = std::move(done);
  state->text = *text;
  state->clear = clear;
  if (!has_selector && !ref && !clear) {
    InsertTypedText(std::move(state));
    return;
  }

  auto focused = base::BindOnce(
      [](std::shared_ptr<TypeState> state, PageSession::Outcome outcome) {
        if (!ResolveLookup(state, std::move(outcome))) {
          return;
        }
        InsertTypedText(std::move(state));
      },
      state);
  if (ref) {
    input::CallOnRef(state->session.get(), *ref,
                     input::RefFunction(FocusBody(clear)), std::move(focused));
    return;
  }
  state->session->Run("Runtime.evaluate",
                      LookupCommand(FocusExpression(selector, clear)),
                      kInputBudget, std::move(focused));
}

void Key(content::WebContents* contents,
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
  std::string key;
  if (!params.contains("key")) {
    return Fail(std::move(done), "invalid_params", "key is required");
  }
  if (!ReadStringOrFail(params, "key", kMaxKeyBytes, &key, done)) {
    return;
  }
  int modifiers = 0;
  if (params.contains("modifiers")) {
    const base::ListValue* list = params.FindList("modifiers");
    if (!list) {
      return Fail(std::move(done), "invalid_params",
                  "modifiers must be an array");
    }
    for (const base::Value& item : *list) {
      const std::string* name = item.GetIfString();
      int bit = 0;
      for (const auto& modifier : kModifiers) {
        if (name && modifier.name == *name) {
          bit = modifier.bit;
        }
      }
      if (bit == 0) {
        return Fail(std::move(done), "invalid_params",
                    "modifiers may only contain \"alt\", \"ctrl\", \"meta\" "
                    "and \"shift\"");
      }
      modifiers |= bit;
    }
  }
  std::optional<KeyStroke> stroke =
      ResolveKey(key, (modifiers & kModifierShift) != 0,
                 (modifiers & kShortcutModifiers) != 0);
  if (!stroke) {
    return Fail(std::move(done), "invalid_params",
                "key must be a single character or one of Enter, Tab, Escape, "
                "Backspace, Delete, Insert, Home, End, PageUp, PageDown, "
                "ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Space and F1 to "
                "F12");
  }
  if (stroke->needs_shift) {
    modifiers |= kModifierShift;
  }
  // A shortcut produces no character, so a text-carrying `keyDown` would type
  // instead of triggering the accelerator.
  if ((modifiers & kShortcutModifiers) != 0) {
    stroke->text.clear();
  }
  if (RejectUrlOrFail(*contents, done)) return;
  std::unique_ptr<PageSession> session = AttachOrFail(contents, done);
  if (!session) return;

  auto state = std::make_shared<KeyState>();
  state->session = std::move(session);
  state->done = std::move(done);
  state->stroke = std::move(*stroke);
  state->modifiers = modifiers;
  if (!ref) {
    DispatchKeyStep(std::move(state), true);
    return;
  }
  // With a reference the key goes to that element: it is focused first.
  PageSession* key_session = state->session.get();
  input::CallOnRef(
      key_session, *ref, input::RefFunction(FocusBody(/*clear=*/false)),
      base::BindOnce(
          [](std::shared_ptr<KeyState> state, PageSession::Outcome outcome) {
            if (!ResolveLookup(state, std::move(outcome))) {
              return;
            }
            DispatchKeyStep(std::move(state), true);
          },
          state));
}

}  // namespace ahoi::control
