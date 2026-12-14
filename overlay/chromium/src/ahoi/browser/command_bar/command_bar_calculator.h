// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CALCULATOR_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CALCULATOR_H_

#include <optional>
#include <string>
#include <string_view>

namespace ahoi {

// The command bar's calculator and `*.new` shortcut table. Both read nothing
// but the typed text and use only the standard library, so the same sources
// and tests also build without a Chromium tree.

// The value of an arithmetic expression as display text, or nothing when the
// input is not one. Understands + - * / (also × ÷ −), parentheses, a leading
// sign and decimal numbers with a point or a comma; multiplication and
// division bind tighter than addition and subtraction. A lone number, an
// unbalanced or incomplete expression, a division by zero and anything with
// other characters are no expression. A trailing "=" is ignored. The result
// has at most ten decimals and a decimal comma when the input used one.
std::optional<std::u16string> EvaluateCalculatorInput(
    std::u16string_view input);

struct NewDocumentShortcut {
  // Canonical lower-case shortcut, for example "doc.new". The address it
  // opens is https://<shortcut>/, which its owner redirects to the new
  // document; Ahoi keeps no vendor URLs that could go stale.
  std::string_view shortcut;
  std::u16string_view german_title;
  std::u16string_view english_title;
};

// A known `*.new` shortcut typed as the whole input, with or without scheme
// and trailing slash, in any letter case. Unknown `.new` hosts stay ordinary
// addresses.
std::optional<NewDocumentShortcut> ResolveNewDocumentShortcut(
    std::u16string_view input);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CALCULATOR_H_
