// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_unit_conversion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "base/strings/strcat.h"

namespace ahoi {

namespace {

constexpr size_t kMaximumInputLength = 96u;
constexpr int kMaximumDigits = 15;
constexpr double kMaximumMagnitude = 1e15;
constexpr int kOrdinaryFractionalDecimals = 2;
constexpr int kSmallValueSignificantDigits = 6;
constexpr int kMaximumFractionalDecimals = 10;

enum class Dimension { kLength, kMass, kVolume, kTemperature };

struct Unit {
  std::u16string_view name;
  Dimension dimension;
  double scale;
  double offset;
  std::u16string_view display;
};

// `base` units are metre, gram and litre. Temperature uses kelvin as base:
// base = value * scale + offset.
constexpr auto kUnits = std::to_array<Unit>({
    {u"mm", Dimension::kLength, 0.001, 0.0, u"mm"},
    {u"cm", Dimension::kLength, 0.01, 0.0, u"cm"},
    {u"m", Dimension::kLength, 1.0, 0.0, u"m"},
    {u"meter", Dimension::kLength, 1.0, 0.0, u"m"},
    {u"metern", Dimension::kLength, 1.0, 0.0, u"m"},
    {u"km", Dimension::kLength, 1000.0, 0.0, u"km"},
    {u"kilometer", Dimension::kLength, 1000.0, 0.0, u"km"},
    {u"kilometern", Dimension::kLength, 1000.0, 0.0, u"km"},
    {u"in", Dimension::kLength, 0.0254, 0.0, u"in"},
    {u"inch", Dimension::kLength, 0.0254, 0.0, u"in"},
    {u"zoll", Dimension::kLength, 0.0254, 0.0, u"in"},
    {u"ft", Dimension::kLength, 0.3048, 0.0, u"ft"},
    {u"fuss", Dimension::kLength, 0.3048, 0.0, u"ft"},
    {u"mi", Dimension::kLength, 1609.344, 0.0, u"mi"},
    {u"mile", Dimension::kLength, 1609.344, 0.0, u"mi"},
    {u"miles", Dimension::kLength, 1609.344, 0.0, u"mi"},
    {u"meile", Dimension::kLength, 1609.344, 0.0, u"mi"},
    {u"meilen", Dimension::kLength, 1609.344, 0.0, u"mi"},
    {u"g", Dimension::kMass, 1.0, 0.0, u"g"},
    {u"gramm", Dimension::kMass, 1.0, 0.0, u"g"},
    {u"kg", Dimension::kMass, 1000.0, 0.0, u"kg"},
    {u"kilogramm", Dimension::kMass, 1000.0, 0.0, u"kg"},
    {u"oz", Dimension::kMass, 28.349523125, 0.0, u"oz"},
    {u"lb", Dimension::kMass, 453.59237, 0.0, u"lb"},
    {u"pfund", Dimension::kMass, 500.0, 0.0, u"Pfund"},
    {u"ml", Dimension::kVolume, 0.001, 0.0, u"ml"},
    {u"l", Dimension::kVolume, 1.0, 0.0, u"l"},
    {u"liter", Dimension::kVolume, 1.0, 0.0, u"l"},
    {u"c", Dimension::kTemperature, 1.0, 273.15, u"°C"},
    {u"celsius", Dimension::kTemperature, 1.0, 273.15, u"°C"},
    {u"f", Dimension::kTemperature, 5.0 / 9.0, 255.3722222222222, u"°F"},
    {u"fahrenheit", Dimension::kTemperature, 5.0 / 9.0, 255.3722222222222,
     u"°F"},
    {u"k", Dimension::kTemperature, 1.0, 0.0, u"K"},
    {u"kelvin", Dimension::kTemperature, 1.0, 0.0, u"K"},
});

bool IsSpace(char16_t character) {
  return character == u' ' || character == u'\t' || character == 0x00a0;
}

std::u16string LowerAscii(std::u16string_view input) {
  std::u16string result;
  result.reserve(input.size());
  for (char16_t character : input) {
    if (character == 0x00b0) {
      continue;
    }
    if (character >= u'A' && character <= u'Z') {
      character = static_cast<char16_t>(character - u'A' + u'a');
    }
    result.push_back(character);
  }
  return result;
}

std::optional<double> ParseNumber(std::u16string_view input,
                                  bool* uses_decimal_comma) {
  if (input.empty() || input.size() > static_cast<size_t>(kMaximumDigits + 2)) {
    return std::nullopt;
  }
  bool negative = false;
  if (input.front() == u'+' || input.front() == u'-') {
    negative = input.front() == u'-';
    input.remove_prefix(1u);
  }
  uint64_t mantissa = 0u;
  int digits = 0;
  int decimals = 0;
  bool separator_seen = false;
  for (char16_t character : input) {
    if (character >= u'0' && character <= u'9') {
      if (++digits > kMaximumDigits) {
        return std::nullopt;
      }
      mantissa = mantissa * 10u + character - u'0';
      decimals += separator_seen ? 1 : 0;
      continue;
    }
    if ((character != u'.' && character != u',') || separator_seen) {
      return std::nullopt;
    }
    separator_seen = true;
    *uses_decimal_comma = character == u',';
  }
  if (digits == 0 || (separator_seen && decimals == 0)) {
    return std::nullopt;
  }
  double value = static_cast<double>(mantissa);
  while (decimals-- > 0) {
    value /= 10.0;
  }
  return negative ? -value : value;
}

std::optional<std::u16string> Format(double value, bool decimal_comma) {
  if (!std::isfinite(value) || std::fabs(value) >= kMaximumMagnitude) {
    return std::nullopt;
  }
  const double magnitude = std::fabs(value);
  int decimals = kOrdinaryFractionalDecimals;
  if (magnitude > 0.0 && magnitude < 0.01) {
    const int leading_zeroes =
        std::max(0, static_cast<int>(std::ceil(-std::log10(magnitude))) - 1);
    decimals = std::min(kMaximumFractionalDecimals,
                        kSmallValueSignificantDigits + leading_zeroes);
  }
  uint64_t scale = 1u;
  for (int index = 0; index < decimals; ++index) {
    scale *= 10u;
  }
  uint64_t whole = static_cast<uint64_t>(magnitude);
  uint64_t fraction = static_cast<uint64_t>(
      std::llround((magnitude - static_cast<double>(whole)) * scale));
  if (fraction >= scale) {
    ++whole;
    fraction = 0u;
  }
  auto digits = [](uint64_t number) {
    std::u16string text;
    do {
      text.insert(text.begin(), static_cast<char16_t>(u'0' + number % 10u));
      number /= 10u;
    } while (number != 0u);
    return text;
  };
  std::u16string result = digits(whole);
  if (fraction != 0u) {
    result.push_back(decimal_comma ? u',' : u'.');
    std::u16string fraction_digits = digits(fraction);
    fraction_digits.insert(
        0u, static_cast<size_t>(decimals) - fraction_digits.size(), u'0');
    while (fraction_digits.back() == u'0') {
      fraction_digits.pop_back();
    }
    result.append(fraction_digits);
  }
  if (value < 0.0 && (whole != 0u || fraction != 0u)) {
    result.insert(result.begin(), u'-');
  }
  return result;
}

const Unit* FindUnit(std::u16string_view input) {
  const std::u16string normalized = LowerAscii(input);
  for (const Unit& unit : kUnits) {
    if (normalized == unit.name) {
      return &unit;
    }
  }
  return nullptr;
}

std::optional<std::array<std::u16string_view, 4>> Split(
    std::u16string_view input) {
  std::array<std::u16string_view, 4> tokens;
  size_t count = 0u;
  while (!input.empty()) {
    while (!input.empty() && IsSpace(input.front())) {
      input.remove_prefix(1u);
    }
    if (input.empty()) {
      break;
    }
    const size_t end = input.find_first_of(u" \t\u00a0");
    if (count == tokens.size()) {
      return std::nullopt;
    }
    tokens[count++] = input.substr(0u, end);
    input = end == std::u16string_view::npos ? std::u16string_view()
                                             : input.substr(end);
  }
  return count == tokens.size()
             ? std::optional<std::array<std::u16string_view, 4>>(tokens)
             : std::nullopt;
}

}  // namespace

std::optional<CommandBarUnitConversion> EvaluateUnitConversionInput(
    std::u16string_view input) {
  if (input.size() > kMaximumInputLength) {
    return std::nullopt;
  }
  const std::optional<std::array<std::u16string_view, 4>> tokens = Split(input);
  if (!tokens.has_value() || (LowerAscii((*tokens)[2]) != u"in" &&
                              LowerAscii((*tokens)[2]) != u"to")) {
    return std::nullopt;
  }
  bool decimal_comma = false;
  const std::optional<double> value = ParseNumber((*tokens)[0], &decimal_comma);
  const Unit* source = FindUnit((*tokens)[1]);
  const Unit* target = FindUnit((*tokens)[3]);
  if (!value.has_value() || !source || !target ||
      source->dimension != target->dimension) {
    return std::nullopt;
  }
  const double converted =
      ((*value * source->scale + source->offset) - target->offset) /
      target->scale;
  const std::optional<std::u16string> result = Format(converted, decimal_comma);
  if (!result.has_value()) {
    return std::nullopt;
  }
  // The result is rounded for display. Keep the validated source token
  // verbatim so the equation agrees with the number we converted.
  const std::u16string_view original = (*tokens)[0];
  return CommandBarUnitConversion{
      .result = base::StrCat({*result, u" ", target->display}),
      .equation = base::StrCat({original, u" ", source->display, u" = ",
                                *result, u" ", target->display}),
  };
}

}  // namespace ahoi
