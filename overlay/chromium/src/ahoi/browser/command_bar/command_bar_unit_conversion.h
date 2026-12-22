// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_UNIT_CONVERSION_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_UNIT_CONVERSION_H_

#include <optional>
#include <string>
#include <string_view>

namespace ahoi {

struct CommandBarUnitConversion {
  // The concise result that is copied when the user accepts the answer.
  std::u16string result;
  // The complete equation displayed below the result.
  std::u16string equation;
};

// Parses a deliberately small, offline conversion grammar:
//   <number> <unit> in|to <unit>
// For example, "15 km in meilen", "32 F to C", or "2,5 kg in lb".
// It only covers stable length, mass, volume and temperature units. Currency
// is intentionally not guessed because a stale rate would be misleading.
std::optional<CommandBarUnitConversion> EvaluateUnitConversionInput(
    std::u16string_view input);

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_UNIT_CONVERSION_H_
