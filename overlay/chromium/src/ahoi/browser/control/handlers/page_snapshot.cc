// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_snapshot.h"

#include <algorithm>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_text.h"
#include "ahoi/browser/control/handlers/page_input_support.h"
#include "ahoi/browser/control/handlers/page_session.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::control {
namespace {

// Reading a large tree takes longer than one input step.
constexpr base::TimeDelta kSnapshotBudget = base::Seconds(10);
constexpr size_t kMaxFilterBytes = 256;
// Deeper nesting is written at this depth; the tree stays readable.
constexpr int kMaxIndentDepth = 24;

constexpr std::string_view kInteractiveRoles[] = {
    "button",   "checkbox",         "combobox",      "link",
    "listbox",  "menuitem",         "menuitemcheckbox", "menuitemradio",
    "option",   "radio",            "searchbox",     "slider",
    "spinbutton", "switch",         "tab",           "textbox",
    "treeitem", "ListBoxOption",    "MenuListOption", "MenuListPopup",
};

// Purely structural nodes: their children are written in their place.
constexpr std::string_view kStructuralRoles[] = {
    "generic", "none", "presentation", "InlineTextBox", "LineBreak",
    "RootWebArea", "WebArea", "Ignored",
};

// State properties worth a word in the listing, in this order.
constexpr std::string_view kStateProperties[] = {
    "checked",  "pressed",  "selected", "expanded", "disabled",
    "required", "readonly", "focused",  "level",    "invalid",
};

// Roles whose `level` is information. A list item's level only repeats the
// nesting and would cost a word on every line of a list.
constexpr std::string_view kLevelRoles[] = {"heading", "treeitem", "row"};

// Nodes read to collect the text of one element without a name.
constexpr size_t kMaxTextNodes = 64;

// Inline formatting inside running text. Collecting text reads through them
// like through structure, so a paragraph with a bold word stays one line;
// a focusable one stays an element of its own. CDP names the role without an
// ARIA counterpart by its internal name, hence "Abbr".
constexpr std::string_view kInlineTextRoles[] = {
    "strong",    "emphasis", "code", "mark", "time", "subscript", "superscript",
    "insertion", "deletion", "Abbr",
};

using NodeMap = std::map<std::string, const base::DictValue*, std::less<>>;

bool Contains(base::span<const std::string_view> list, std::string_view item) {
  return std::ranges::find(list, item) != list.end();
}

const std::string* AxString(const base::DictValue& node, std::string_view key) {
  const base::DictValue* value = node.FindDict(key);
  return value ? value->FindString("value") : nullptr;
}

// Page text with a backslash before `[`, `]`, `\` and, inside quotes, `"`.
// A name like `OK" [ref=e99]` can then neither close the quote nor pose as a
// reference: the real reference always ends the line unescaped.
void AppendEscaped(std::string& out, std::string_view text, bool quote) {
  for (char c : text) {
    if ((quote && c == '"') || c == '[' || c == ']' || c == '\\') {
      out += '\\';
    }
    out += c;
  }
}

std::string Quoted(std::string_view text) {
  std::string out = "\"";
  AppendEscaped(out, text, /*quote=*/true);
  out += '"';
  return out;
}

// Text of an AXValue `value` member of any JSON type.
std::string AxValueText(const base::Value* value) {
  if (!value) {
    return std::string();
  }
  if (const std::string* text = value->GetIfString()) {
    return *text;
  }
  if (std::optional<bool> flag = value->GetIfBool()) {
    return *flag ? "true" : "false";
  }
  if (std::optional<int> number = value->GetIfInt()) {
    return base::NumberToString(*number);
  }
  if (std::optional<double> number = value->GetIfDouble()) {
    return base::NumberToString(*number);
  }
  return std::string();
}

struct States {
  // "checked, disabled, level=2" for the listing.
  std::string all;
  // The same without "focused", for the change report: focus moves with
  // nearly every action and would report two elements per step.
  std::string without_focus;
  bool focusable = false;
  bool focused = false;
};

// False booleans are left out except for the states where "false" is
// information (checked, pressed, expanded, selected).
States ReadStates(const base::DictValue& node, std::string_view role) {
  States states;
  const base::ListValue* properties = node.FindList("properties");
  if (!properties) {
    return states;
  }
  std::map<std::string, std::string, std::less<>> found;
  for (const base::Value& entry : *properties) {
    const base::DictValue* property = entry.GetIfDict();
    const std::string* name = property ? property->FindString("name") : nullptr;
    const base::DictValue* value = property ? property->FindDict("value") : nullptr;
    if (!name || !value) {
      continue;
    }
    const std::string text = AxValueText(value->Find("value"));
    if (*name == "focusable") {
      states.focusable = text == "true";
      continue;
    }
    found[*name] = text;
  }
  std::vector<std::string> words;
  std::vector<std::string> words_without_focus;
  for (std::string_view state : kStateProperties) {
    const auto it = found.find(state);
    if (it == found.end() || it->second.empty() ||
        (state == "level" && !Contains(kLevelRoles, role))) {
      continue;
    }
    const bool informative_false = state == "checked" || state == "pressed" ||
                                   state == "expanded" || state == "selected";
    std::string word;
    if (it->second == "true") {
      word = std::string(state);
    } else if (it->second == "false") {
      if (informative_false) {
        word = std::string(state) + "=false";
      }
    } else if (state != "invalid") {
      word = std::string(state) + "=" + OneLine(it->second, 16);
    }
    if (word.empty()) {
      continue;
    }
    if (state == "focused") {
      states.focused = true;
    } else {
      words_without_focus.push_back(word);
    }
    words.push_back(std::move(word));
  }
  states.all = base::JoinString(words, ", ");
  states.without_focus = base::JoinString(words_without_focus, ", ");
  return states;
}

// The text below an element that has no name (a list item, a paragraph, a
// status line): the StaticText nodes in document order, list markers left
// out. With `text_only`, any other element below answers nullopt, because the
// tree writes that element itself; so does a subtree larger than
// kMaxTextNodes. Without it, a nested element of `own_role` is left out: a
// role filter writes that element on its own line. An empty text is nullopt.
// Two pieces are joined with a space unless one brings it; the tree does not
// say whether they touch, so "1.<b>20</b>" reads "1. 20".
std::optional<std::string> SubtreeText(const NodeMap& by_id,
                                       const base::DictValue& node,
                                       bool text_only,
                                       std::string_view own_role) {
  std::string text;
  std::vector<std::string> stack;
  auto push_children = [&stack](const base::DictValue& parent) {
    const base::ListValue* children = parent.FindList("childIds");
    if (!children) {
      return;
    }
    for (auto it = children->rbegin(); it != children->rend(); ++it) {
      if (const std::string* child = it->GetIfString()) {
        stack.push_back(*child);
      }
    }
  };
  push_children(node);
  size_t visits = 0;
  bool cut = false;
  while (!stack.empty()) {
    // The visit budget also ends a malformed tree that loops.
    if (++visits > kMaxTextNodes || text.size() > kMaxSnapshotLabelBytes) {
      cut = true;
      break;
    }
    const std::string id = std::move(stack.back());
    stack.pop_back();
    const auto found = by_id.find(id);
    if (found == by_id.end()) {
      continue;
    }
    const base::DictValue& child = *found->second;
    const std::string* role_value = AxString(child, "role");
    const std::string_view role =
        role_value ? std::string_view(*role_value) : std::string_view();
    const bool ignored = child.FindBool("ignored").value_or(false);
    if (role == "ListMarker") {
      continue;
    }
    if (role == "StaticText" || role == "LineBreak") {
      const std::string* name = AxString(child, "name");
      if (!ignored && name && !name->empty()) {
        // Separate two pieces unless one already brings the space.
        if (!text.empty() && !base::IsAsciiWhitespace(text.back()) &&
            !base::IsAsciiWhitespace(name->front())) {
          text += ' ';
        }
        text += *name;
      }
      continue;
    }
    if (!text_only && base::EqualsCaseInsensitiveASCII(role, own_role)) {
      continue;
    }
    if (text_only && !ignored && !Contains(kStructuralRoles, role) &&
        (!Contains(kInlineTextRoles, role) ||
         ReadStates(child, role).focusable)) {
      return std::nullopt;
    }
    push_children(child);
  }
  if (cut && text_only) {
    return std::nullopt;
  }
  constexpr std::string_view kEllipsis = "\xE2\x80\xA6";
  std::string line = OneLine(text, kMaxSnapshotLabelBytes);
  if (cut && !line.empty() && !line.ends_with(kEllipsis)) {
    line = OneLine(line + std::string(kEllipsis), kMaxSnapshotLabelBytes);
  }
  if (line.empty()) {
    return std::nullopt;
  }
  return line;
}

// `role "name" = "value" [states]` or, for an element described by its text,
// `role [states]: text`. An empty `role` is left out, so is every empty part.
std::string Describe(std::string_view role,
                     std::string_view name,
                     std::string_view value,
                     std::string_view states,
                     std::string_view text) {
  std::string out(role);
  auto add = [&out](std::string_view piece) {
    if (!out.empty()) {
      out += ' ';
    }
    out += piece;
  };
  if (!name.empty()) {
    add(Quoted(name));
  }
  if (!value.empty() && value != name) {
    add("= " + Quoted(value));
  }
  if (!states.empty()) {
    add("[" + std::string(states) + "]");
  }
  if (!text.empty()) {
    if (!out.empty()) {
      out += ": ";
    }
    AppendEscaped(out, text, /*quote=*/false);
  }
  return out;
}

struct Pending {
  std::string id;
  int depth = 0;
  std::string parent_name;
};

}  // namespace

std::optional<int> ParseRef(std::string_view ref) {
  if (ref.size() < 2 || ref.size() > 11 || ref.front() != 'e') {
    return std::nullopt;
  }
  int64_t number = 0;
  for (char digit : ref.substr(1)) {
    if (digit < '0' || digit > '9') {
      return std::nullopt;
    }
    number = number * 10 + (digit - '0');
  }
  if (number < 1 || number > std::numeric_limits<int>::max() ||
      ref[1] == '0') {
    return std::nullopt;
  }
  return static_cast<int>(number);
}

std::string RefForNode(int backend_node_id) {
  return "e" + base::NumberToString(backend_node_id);
}

SnapshotText::SnapshotText() = default;
SnapshotText::SnapshotText(SnapshotText&&) = default;
SnapshotText& SnapshotText::operator=(SnapshotText&&) = default;
SnapshotText::~SnapshotText() = default;

SnapshotText FormatAxTree(const base::ListValue& nodes,
                          const SnapshotOptions& options) {
  SnapshotText out;
  NodeMap by_id;
  std::string root_id;
  for (const base::Value& entry : nodes) {
    const base::DictValue* node = entry.GetIfDict();
    const std::string* id = node ? node->FindString("nodeId") : nullptr;
    if (!id) {
      continue;
    }
    by_id.emplace(*id, node);
    if (root_id.empty() && !node->contains("parentId")) {
      root_id = *id;
    }
  }
  if (root_id.empty()) {
    return out;
  }
  const bool by_role = !options.role.empty();
  const bool flat =
      options.interactive_only || by_role || !options.text.empty();
  const std::string wanted_text = base::ToLowerASCII(options.text);

  std::vector<Pending> stack = {{root_id, -1, std::string()}};
  std::set<std::string, std::less<>> visited;
  while (!stack.empty()) {
    Pending current = std::move(stack.back());
    stack.pop_back();
    if (!visited.insert(current.id).second) {
      continue;
    }
    const auto found = by_id.find(current.id);
    if (found == by_id.end()) {
      continue;
    }
    const base::DictValue& node = *found->second;
    const std::string* role_value = AxString(node, "role");
    const std::string role = role_value ? *role_value : std::string();
    if (role == "ListMarker") {
      // The bullet or number of a list item, never worth a line.
      continue;
    }
    const std::string* raw_name = AxString(node, "name");
    const std::string name =
        raw_name ? OneLine(*raw_name, kMaxSnapshotLabelBytes) : std::string();
    const bool ignored = node.FindBool("ignored").value_or(false);
    const States states = ReadStates(node, role);
    const bool interactive =
        Contains(kInteractiveRoles, role) ||
        (states.focusable && role != "RootWebArea" && role != "Iframe");
    const bool text_node = role == "StaticText";

    bool write = !ignored && !Contains(kStructuralRoles, role);
    if (text_node && (name.empty() || name == current.parent_name)) {
      write = false;
    }
    if (write && options.interactive_only && !interactive) {
      write = false;
    }
    if (write && by_role &&
        !base::EqualsCaseInsensitiveASCII(role, options.role)) {
      write = false;
    }
    // An element without a name is described by the text below it. Outside a
    // role filter only a pure text subtree of a non-operable element
    // qualifies, and its lines are then not written a second time; a role
    // filter writes no children, so there every element gets its text. An
    // element with a value shows that instead; its text would repeat it.
    std::optional<std::string> inner_text;
    const bool has_value = node.FindDict("value") != nullptr;
    if (write && !text_node && name.empty() && !has_value &&
        (by_role || !interactive)) {
      inner_text =
          SubtreeText(by_id, node, /*text_only=*/!by_role, options.role);
    }
    const std::string& label = text_node || !inner_text ? name : *inner_text;
    if (write && !wanted_text.empty() &&
        base::ToLowerASCII(label).find(wanted_text) == std::string::npos) {
      write = false;
    }

    int child_depth = current.depth;
    if (write) {
      const std::string value =
          text_node ? std::string()
                    : OneLine(AxValueText(node.FindDict("value")
                                              ? node.FindDict("value")->Find(
                                                    "value")
                                              : nullptr),
                              kMaxSnapshotLabelBytes);
      // A role filter names the role once, in the request.
      const std::string_view role_word =
          by_role     ? std::string_view()
          : text_node ? std::string_view("text")
                      : std::string_view(role);
      std::string description =
          text_node ? Describe(role_word, {}, {}, {}, name)
                    : Describe(role_word, inner_text ? std::string() : name,
                               value, states.all,
                               inner_text ? *inner_text : std::string());
      if (description.empty()) {
        description = role;
      }
      std::string line =
          flat ? std::string()
               : std::string(static_cast<size_t>(
                                 2 * std::clamp(current.depth + 1, 0,
                                                kMaxIndentDepth)),
                             ' ') +
                     "- ";
      line += description;
      // Text is not an element. A role or interactive listing is for
      // reading many lines, so there only the elements a tool can operate
      // carry a reference; a text filter finds a target and keeps it.
      const std::optional<int> backend = node.FindInt("backendDOMNodeId");
      if (!text_node &&
          (interactive || !flat || !wanted_text.empty()) && backend &&
          *backend > 0) {
        const std::string ref = RefForNode(*backend);
        line += " [ref=" + ref + "]";
        ++out.refs;
        if (interactive) {
          out.elements.Set(ref, Describe(role, name, value,
                                         states.without_focus, {}));
          if (states.focused) {
            out.focused_ref = ref;
          }
        }
      }
      line += "\n";
      if (out.text.size() + line.size() > options.max_chars) {
        out.truncated = true;
        break;
      }
      out.text += line;
      ++out.lines;
      child_depth = current.depth + 1;
      if (inner_text && !by_role) {
        continue;
      }
    }

    const base::ListValue* children = node.FindList("childIds");
    if (!children) {
      continue;
    }
    // Reverse push keeps document order on the stack.
    for (auto it = children->rbegin(); it != children->rend(); ++it) {
      if (const std::string* child = it->GetIfString()) {
        stack.push_back({*child, child_depth, name});
      }
    }
  }
  return out;
}

base::DictValue DiffElements(const base::DictValue& before,
                             const base::DictValue& after,
                             size_t max_entries) {
  base::ListValue added;
  base::ListValue removed;
  base::ListValue changed;
  int more = 0;
  auto append = [&more, max_entries](base::ListValue& list,
                                     const std::string& line,
                                     std::string_view ref) {
    if (list.size() < max_entries) {
      list.Append(line + " [ref=" + std::string(ref) + "]");
    } else {
      ++more;
    }
  };
  for (const auto [ref, line] : before) {
    const base::Value* now = after.Find(ref);
    const std::string* old_text = line.GetIfString();
    if (!old_text) {
      continue;
    }
    if (!now) {
      append(removed, *old_text, ref);
    } else if (const std::string* new_text = now->GetIfString();
               new_text && *new_text != *old_text) {
      // The state now; the agent knows the one before from its snapshot.
      append(changed, *new_text, ref);
    }
  }
  for (const auto [ref, line] : after) {
    const std::string* text = line.GetIfString();
    if (text && !before.contains(ref)) {
      append(added, *text, ref);
    }
  }
  // Only what happened: an action without a visible effect answers {}.
  base::DictValue diff;
  if (!added.empty()) {
    diff.Set("added", std::move(added));
  }
  if (!removed.empty()) {
    diff.Set("removed", std::move(removed));
  }
  if (!changed.empty()) {
    diff.Set("changed", std::move(changed));
  }
  if (more > 0) {
    diff.Set("more", more);
  }
  return diff;
}

base::DictValue DiffSnapshots(const SnapshotText& before,
                              const SnapshotText& after,
                              size_t max_entries) {
  base::DictValue diff =
      DiffElements(before.elements, after.elements, max_entries);
  if (!after.focused_ref.empty() && after.focused_ref != before.focused_ref) {
    diff.Set("focus", after.focused_ref);
  }
  return diff;
}

namespace {

void RunAxTree(content::WebContents* contents,
               std::optional<std::string> frame_id,
               SnapshotOptions options,
               DeferredCompletion& done,
               base::OnceCallback<void(std::optional<SnapshotText>,
                                       ControlResult)> answer) {
  std::unique_ptr<PageSession> session = input::AttachOrFail(contents, done);
  if (!session) {
    return;
  }
  PageSession* raw = session.get();
  base::DictValue command;
  if (frame_id) {
    command.Set("frameId", *frame_id);
  }
  raw->Run("Accessibility.getFullAXTree", std::move(command), kSnapshotBudget,
           base::BindOnce(
               [](std::unique_ptr<PageSession> session,
                  SnapshotOptions options,
                  base::OnceCallback<void(std::optional<SnapshotText>,
                                          ControlResult)> answer,
                  PageSession::Outcome outcome) {
                 const base::ListValue* nodes =
                     outcome.status == PageSession::Status::kOk
                         ? outcome.value.FindList("nodes")
                         : nullptr;
                 if (!nodes) {
                   std::move(answer).Run(
                       std::nullopt,
                       FailedOutcome(outcome,
                                     "the page returned no accessibility tree"));
                   return;
                 }
                 std::move(answer).Run(FormatAxTree(*nodes, options),
                                       ControlResult());
               },
               std::move(session), std::move(options), std::move(answer)));
}

bool ReadFilter(const ControlParams& params,
                std::string_view key,
                std::string* out,
                DeferredCompletion& done) {
  if (!params.contains(key)) {
    return true;
  }
  return input::ReadStringOrFail(params, key, kMaxFilterBytes, out, done);
}

}  // namespace

void Snapshot(content::WebContents* contents,
              const ControlParams& params,
              DeferredCompletion done) {
  if (!contents) {
    return input::Fail(std::move(done), "not_found", "the tab has no page");
  }
  SnapshotOptions options;
  if (params.contains("interactive")) {
    const std::optional<bool> interactive = params.FindBool("interactive");
    if (!interactive) {
      return input::Fail(std::move(done), "invalid_params",
                         "interactive must be a boolean");
    }
    options.interactive_only = *interactive;
  }
  if (params.contains("maxChars")) {
    const std::optional<int> max_chars = params.FindInt("maxChars");
    if (!max_chars || *max_chars < static_cast<int>(kMinSnapshotChars) ||
        *max_chars > static_cast<int>(kMaxSnapshotChars)) {
      return input::Fail(std::move(done), "invalid_params",
                         "maxChars must be an integer from 500 to 200000");
    }
    options.max_chars = static_cast<size_t>(*max_chars);
  }
  if (!ReadFilter(params, "role", &options.role, done) ||
      !ReadFilter(params, "text", &options.text, done)) {
    return;
  }
  std::optional<std::string> frame_id;
  if (const std::string* frame = params.FindString("frameId")) {
    frame_id = *frame;
  }
  if (input::RejectUrlOrFail(*contents, done)) {
    return;
  }
  // The tab title is in `tab.list`; the answer carries what the agent reads.
  base::DictValue page;
  page.Set("url", contents->GetLastCommittedURL().spec());
  auto shared_done = std::make_shared<DeferredCompletion>(std::move(done));
  RunAxTree(
      contents, std::move(frame_id), options, *shared_done,
      base::BindOnce(
          [](std::shared_ptr<DeferredCompletion> done, base::DictValue page,
             std::optional<SnapshotText> text, ControlResult error) {
            if (!*done) {
              return;
            }
            if (!text) {
              std::move(*done).Run(std::move(error));
              return;
            }
            page.Set("snapshot", std::move(text->text));
            if (text->truncated) {
              page.Set("truncated", true);
            }
            std::move(*done).Run(ControlResult::Success(std::move(page)));
          },
          shared_done, std::move(page)));
}

void CaptureElements(
    content::WebContents* contents,
    base::OnceCallback<void(std::optional<SnapshotText>)> done) {
  if (!contents || !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    std::move(done).Run(std::nullopt);
    return;
  }
  SnapshotOptions options;
  options.interactive_only = true;
  options.max_chars = kMaxSnapshotChars;
  // AttachOrFail answers a DeferredCompletion; translate it into "no capture".
  auto shared = std::make_shared<
      base::OnceCallback<void(std::optional<SnapshotText>)>>(
      std::move(done));
  DeferredCompletion attach_failed = base::BindOnce(
      [](std::shared_ptr<
             base::OnceCallback<void(std::optional<SnapshotText>)>> done,
         ControlResult) {
        if (*done) {
          std::move(*done).Run(std::nullopt);
        }
      },
      shared);
  RunAxTree(contents, std::nullopt, options, attach_failed,
            base::BindOnce(
                [](std::shared_ptr<base::OnceCallback<void(
                       std::optional<SnapshotText>)>> done,
                   std::optional<SnapshotText> text, ControlResult) {
                  if (*done) {
                    std::move(*done).Run(std::move(text));
                  }
                },
                shared));
}

}  // namespace ahoi::control
