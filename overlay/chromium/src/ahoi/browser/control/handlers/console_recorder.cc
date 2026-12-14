// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/console_recorder.h"

#include <algorithm>
#include <string>
#include <utility>

#include "ahoi/browser/control/control_text.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

std::string LevelName(blink::mojom::ConsoleMessageLevel level) {
  switch (level) {
    case blink::mojom::ConsoleMessageLevel::kVerbose:
      return "debug";
    case blink::mojom::ConsoleMessageLevel::kInfo:
      return "info";
    case blink::mojom::ConsoleMessageLevel::kWarning:
      return "warning";
    case blink::mojom::ConsoleMessageLevel::kError:
      return "error";
  }
  return "info";
}

std::string Bounded(std::string text) {
  if (text.size() <= kMaxConsoleTextBytes) {
    return text;
  }
  std::string cut;
  base::TruncateUTF8ToByteSize(text, kMaxConsoleTextBytes, &cut);
  return cut;
}

}  // namespace

ConsoleBuffer::ConsoleBuffer() = default;
ConsoleBuffer::~ConsoleBuffer() = default;

void ConsoleBuffer::Add(std::string level,
                        std::string text,
                        std::string source,
                        int line,
                        bool same_origin) {
  Entry entry;
  entry.seq = next_seq_++;
  entry.level = std::move(level);
  entry.text = Bounded(std::move(text));
  entry.source = std::move(source);
  entry.line = line;
  entry.same_origin = same_origin;
  entries_.push_back(std::move(entry));
  while (entries_.size() > kConsoleCapacity) {
    entries_.pop_front();
  }
}

base::DictValue ConsoleBuffer::Read(int64_t since,
                                    size_t limit,
                                    bool errors_only,
                                    bool include_foreign) const {
  const int64_t start = std::max<int64_t>(since, 1);
  const int64_t oldest = entries_.empty() ? next_seq_ : entries_.front().seq;
  const int64_t dropped = start < oldest ? oldest - start : 0;
  // Where the next call continues: after the last entry looked at, or at the
  // end of the buffer once everything was looked at.
  int64_t next = std::max(start, next_seq_);
  base::ListValue list;
  int hidden = 0;
  for (const Entry& entry : entries_) {
    if (entry.seq < start) {
      continue;
    }
    if (list.size() >= limit) {
      next = entry.seq;
      break;
    }
    if (errors_only && entry.level != "error") {
      continue;
    }
    if (!entry.same_origin && !include_foreign) {
      ++hidden;
      continue;
    }
    base::DictValue item;
    item.Set("seq", static_cast<double>(entry.seq));
    item.Set("level", entry.level);
    item.Set("text", entry.text);
    if (!entry.source.empty()) {
      item.Set("source", entry.source);
    }
    if (entry.line > 0) {
      item.Set("line", entry.line);
    }
    list.Append(std::move(item));
  }
  base::DictValue result;
  result.Set("entries", std::move(list));
  result.Set("next", static_cast<double>(next));
  result.Set("dropped", static_cast<double>(dropped));
  result.Set("hiddenForeign", hidden);
  return result;
}

ConsoleRecorder::ConsoleRecorder(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<ConsoleRecorder>(*contents) {}

ConsoleRecorder::~ConsoleRecorder() = default;

void ConsoleRecorder::OnDidAddMessageToConsole(
    content::RenderFrameHost* source_frame,
    blink::mojom::ConsoleMessageLevel log_level,
    const std::u16string& message,
    int32_t line_no,
    const std::u16string& source_id,
    const std::optional<std::u16string>& untrusted_stack_trace) {
  bool same_origin = true;
  if (source_frame && web_contents()) {
    same_origin = source_frame->GetLastCommittedOrigin().IsSameOriginWith(
        web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  }
  buffer_.Add(LevelName(log_level), base::UTF16ToUTF8(message),
              UrlWithoutQuery(GURL(base::UTF16ToUTF8(source_id))),
              static_cast<int>(line_no), same_origin);
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(ConsoleRecorder);

ControlResult ReadConsole(content::WebContents* contents,
                          const ControlParams& params,
                          const ScopeSet& scopes) {
  if (!contents) {
    return ControlResult::Error("not_found", "the tab has no page");
  }
  int64_t since = 0;
  if (const base::Value* value = params.Find("since")) {
    const std::optional<double> number = value->GetIfDouble();
    if (!number || *number < 0 || *number > 9007199254740991.0 ||
        *number != static_cast<double>(static_cast<int64_t>(*number))) {
      return ControlResult::Error("invalid_params",
                                  "since must be a non-negative integer");
    }
    since = static_cast<int64_t>(*number);
  }
  int limit = kDefaultConsoleLimit;
  if (params.contains("limit")) {
    const std::optional<int> value = params.FindInt("limit");
    if (!value || *value < 1 || *value > kMaxConsoleLimit) {
      return ControlResult::Error("invalid_params",
                                  "limit must be an integer from 1 to 500");
    }
    limit = *value;
  }
  const base::Value* errors_value = params.Find("errorsOnly");
  const base::Value* stop_value = params.Find("stop");
  if ((errors_value && !errors_value->is_bool()) ||
      (stop_value && !stop_value->is_bool())) {
    return ControlResult::Error("invalid_params",
                                "errorsOnly and stop must be booleans");
  }
  const bool errors_only = errors_value && errors_value->GetBool();
  const bool stop = stop_value && stop_value->GetBool();
  if (stop) {
    contents->RemoveUserData(ConsoleRecorder::UserDataKey());
    base::DictValue result;
    result.Set("stopped", true);
    return ControlResult::Success(std::move(result));
  }
  const bool started = !ConsoleRecorder::FromWebContents(contents);
  if (started) {
    ConsoleRecorder::CreateForWebContents(contents);
  }
  base::DictValue result =
      ConsoleRecorder::FromWebContents(contents)->buffer().Read(
          since, static_cast<size_t>(limit), errors_only,
          scopes.Has(Scope::kPageScript));
  result.Set("started", started);
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control
