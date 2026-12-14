// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SNAPSHOT_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SNAPSHOT_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "base/functional/callback.h"
#include "base/values.h"

namespace content {
class WebContents;
}  // namespace content

namespace ahoi::control {

// P12: `page.snapshot`, the accessibility tree of a page as compact text with
// a stable reference per element, and the change report the input tools add
// to their answer.
//
// A reference is `e<N>`, N being the DevTools backend node id of the element.
// That id belongs to the renderer and stays the same for the element's life,
// across DevTools sessions, so a reference from one call is valid in the next
// as long as the element exists. A reference never encodes a selector, and
// page text in a line escapes `[`, `]`, `\` and, inside quotes, `"`, so a page
// cannot steer a reference or fake one.
//
// Lines (#72, kept short because an agent reads every character):
//   role "name" = "value" [states] [ref=eN]   an element with a name
//   role [states]: text [ref=eN]              an element described by its text
//   text: page text                           text outside such an element
// The full tree indents each line under its parent with "- ". A filtered
// listing (`interactive`, `role`, `text`) is flat without indent or dash and
// a role filter leaves the role word out. Under `interactive` or `role` only
// elements a tool can operate carry a reference; a `text` hit keeps its own.
// Text never carries one.

// `e<N>` with N in 1 .. INT_MAX, or nullopt.
std::optional<int> ParseRef(std::string_view ref);
std::string RefForNode(int backend_node_id);

inline constexpr size_t kDefaultSnapshotChars = 20000;
inline constexpr size_t kMinSnapshotChars = 500;
inline constexpr size_t kMaxSnapshotChars = 200000;
// Accessible names and values longer than this are cut with "…".
inline constexpr size_t kMaxSnapshotLabelBytes = 160;

struct SnapshotOptions {
  // Only elements a user can operate (buttons, links, fields, …).
  bool interactive_only = false;
  size_t max_chars = kDefaultSnapshotChars;
  // Optional filters (C03/C11): a role, compared case-insensitively, and a
  // text the accessible name must contain. A filtered snapshot is flat.
  std::string role;
  std::string text;
};

struct SnapshotText {
  SnapshotText();
  SnapshotText(SnapshotText&&);
  SnapshotText& operator=(SnapshotText&&);
  ~SnapshotText();

  std::string text;
  int lines = 0;
  int refs = 0;
  bool truncated = false;
  // Reference → one-line description of every interactive element that was
  // written, for the change report: role and all, without "focused".
  base::DictValue elements;
  // Reference of the focused element among them, or empty.
  std::string focused_ref;
};

// Formats the `nodes` of CDP `Accessibility.getFullAXTree`. Pure: it reads
// role, name, value, the state properties and `backendDOMNodeId`, skips
// ignored and purely structural nodes and list markers, and never follows more
// than one parent per node, so a malformed tree cannot loop. An element
// without a name (a list item, a paragraph) is described by the text below it.
SnapshotText FormatAxTree(const base::ListValue& nodes,
                          const SnapshotOptions& options);

// Compares two `elements` maps:
//   {"added": [<line>], "removed": [<line>], "changed": [<line>],
//    "more": <int>}
// each line ending in its reference, "changed" with the state after the
// action. Empty lists are left out, at most `max_entries` entries per list;
// `more` counts what was left out. Pure.
base::DictValue DiffElements(const base::DictValue& before,
                             const base::DictValue& after,
                             size_t max_entries);

// `page.snapshot`.
// Params: `interactive` (bool, default false), `maxChars` (int, 500 ..
// 200000, default 20000), `role` and `text` (strings, 1 .. 256 bytes),
// `frameId` (a frame from `page.frames`; the registry checks its origin).
// Result: {"snapshot": <text>, "url", "truncated": true (only when cut)}.
void Snapshot(content::WebContents* contents,
              const ControlParams& params,
              DeferredCompletion done);

// DiffElements of two captures plus `"focus": <ref>` when another element
// took the focus. Focus is not a change of the element itself, but after
// `page.key Tab` it is the whole effect. Pure.
base::DictValue DiffSnapshots(const SnapshotText& before,
                              const SnapshotText& after,
                              size_t max_entries);

// The interactive elements of the page's main frame (see SnapshotText), or
// nullopt when the page cannot be read. Used before and after an input
// action.
void CaptureElements(
    content::WebContents* contents,
    base::OnceCallback<void(std::optional<SnapshotText>)> done);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SNAPSHOT_H_
