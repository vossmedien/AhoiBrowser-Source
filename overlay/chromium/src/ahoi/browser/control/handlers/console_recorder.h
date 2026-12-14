// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_CONSOLE_RECORDER_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_CONSOLE_RECORDER_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "base/values.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"

namespace ahoi::control {

// Z7, C23: console lines and page errors of one tab, from the moment a client
// subscribed (the first `page.console` call on that tab) until the tab closes
// or a client calls `page.console` with `stop: true`.
//
// The recorder keeps nothing on disk and nothing across restarts. It holds at
// most kConsoleCapacity entries per tab; older ones are dropped and counted,
// so a reader learns that it missed lines. Lines from a frame with a foreign
// origin are only handed to a token that may run page scripts (see
// page_frames.h).

inline constexpr size_t kConsoleCapacity = 1000;
inline constexpr size_t kMaxConsoleTextBytes = 2000;
inline constexpr int kDefaultConsoleLimit = 100;
inline constexpr int kMaxConsoleLimit = 500;

// The pure ring buffer, testable without a WebContents.
class ConsoleBuffer {
 public:
  struct Entry {
    int64_t seq = 0;
    // "debug", "info", "warning" or "error"; errors include uncaught
    // exceptions, which the renderer reports as error-level console lines.
    std::string level;
    std::string text;
    std::string source;
    int line = 0;
    bool same_origin = true;
  };

  ConsoleBuffer();
  ~ConsoleBuffer();

  void Add(std::string level,
           std::string text,
           std::string source,
           int line,
           bool same_origin);

  // {"entries": [...], "next": <seq>, "dropped": <int>, "hiddenForeign": <int>}
  // Entries with `seq >= since`, at most `limit`, optionally errors only.
  // `dropped` counts entries after `since` that the buffer already discarded.
  base::DictValue Read(int64_t since,
                       size_t limit,
                       bool errors_only,
                       bool include_foreign) const;

  size_t size() const { return entries_.size(); }

 private:
  std::deque<Entry> entries_;
  int64_t next_seq_ = 1;
};

class ConsoleRecorder
    : public content::WebContentsObserver,
      public content::WebContentsUserData<ConsoleRecorder> {
 public:
  ~ConsoleRecorder() override;

  ConsoleRecorder(const ConsoleRecorder&) = delete;
  ConsoleRecorder& operator=(const ConsoleRecorder&) = delete;

  const ConsoleBuffer& buffer() const { return buffer_; }

  // content::WebContentsObserver:
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override;

 private:
  friend class content::WebContentsUserData<ConsoleRecorder>;
  explicit ConsoleRecorder(content::WebContents* contents);

  ConsoleBuffer buffer_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

// `page.console`.
// Params: `since` (int >= 0, default 0), `limit` (1 .. 500, default 100),
// `errorsOnly` (bool), `stop` (bool: end the recording for this tab).
// Result: the ConsoleBuffer::Read() payload plus `started` (true on the call
// that began the recording) or `{"stopped": true}`.
ControlResult ReadConsole(content::WebContents* contents,
                          const ControlParams& params,
                          const ScopeSet& scopes);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_CONSOLE_RECORDER_H_
