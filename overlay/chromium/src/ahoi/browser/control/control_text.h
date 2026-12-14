// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_TEXT_H_
#define AHOI_BROWSER_CONTROL_CONTROL_TEXT_H_

#include <cstddef>
#include <string>
#include <string_view>

class GURL;

namespace ahoi::control {

// Text that comes from a client or a page and ends up in front of a person or
// in a one-line listing. Both helpers drop C0/C1 control characters, DEL and
// the bidirectional formatting characters (U+200E/F, U+202A-E, U+2066-9), turn
// every run of whitespace into one space, trim, and cut at a UTF-8 boundary.
// Invalid UTF-8 is replaced, never passed through.

// A client name for the sidebar indicator: at most 40 bytes, "…" when cut, and
// "Client" when nothing printable is left.
inline constexpr size_t kMaxDisplayClientNameBytes = 40;
std::string DisplayClientName(std::string_view name);

// One line of page text (accessible names, values, console messages): at most
// `max_bytes`, with "…" when cut.
std::string OneLine(std::string_view text, size_t max_bytes);

// `url` without query and fragment (Z8, A09). Anything that is not a valid
// standard URL is reduced to its scheme so no path secret leaks either.
std::string UrlWithoutQuery(const GURL& url);

// `text` with every embedded `scheme://…` URL passed through UrlWithoutQuery,
// for free text that may quote a request URL (console and page errors). A URL
// ends at whitespace or one of the quote and bracket characters.
std::string TextWithoutUrlQueries(std::string_view text);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_TEXT_H_
