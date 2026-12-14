// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_calculator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace ahoi {

namespace {

constexpr size_t kMaximumExpressionLength = 128u;
constexpr int kMaximumNestingDepth = 32;
// Every digit of a typed number is exact in a double up to here.
constexpr int kMaximumNumberDigits = 15;
constexpr int kMaximumResultDecimals = 10;
constexpr double kMaximumResultMagnitude = 1e15;

constexpr char16_t kMultiplicationSign = 0x00d7;
constexpr char16_t kDivisionSign = 0x00f7;
constexpr char16_t kMinusSign = 0x2212;
constexpr char16_t kNoBreakSpace = 0x00a0;

bool IsSpace(char16_t character) {
  return character == u' ' || character == u'\t' || character == kNoBreakSpace;
}

bool IsDigit(char16_t character) {
  return character >= u'0' && character <= u'9';
}

std::u16string_view Trim(std::u16string_view text) {
  while (!text.empty() && IsSpace(text.front())) {
    text.remove_prefix(1u);
  }
  while (!text.empty() && IsSpace(text.back())) {
    text.remove_suffix(1u);
  }
  return text;
}

double PowerOfTen(int exponent) {
  double power = 1.0;
  for (int index = 0; index < exponent; ++index) {
    power *= 10.0;
  }
  return power;
}

// A value the calculator still shows exactly. An intermediate result beyond
// this would round silently and could come back as a wrong small number.
std::optional<double> InRange(double value) {
  if (!std::isfinite(value) || std::fabs(value) >= kMaximumResultMagnitude) {
    return std::nullopt;
  }
  return value;
}

// Recursive descent over
//   expression := term (('+' | '-') term)*
//   term       := factor (('*' | '/') factor)*
//   factor     := ('+' | '-') factor | number | '(' expression ')'
class Parser {
 public:
  explicit Parser(std::u16string_view text) : text_(text) {}

  std::optional<double> Parse() {
    const std::optional<double> value = ParseExpression(0);
    SkipSpaces();
    if (!value.has_value() || position_ != text_.size() ||
        binary_operations_ == 0) {
      return std::nullopt;
    }
    return value;
  }

  bool uses_decimal_comma() const { return uses_decimal_comma_; }

 private:
  void SkipSpaces() {
    while (position_ < text_.size() && IsSpace(text_[position_])) {
      ++position_;
    }
  }

  // The next character after spaces, or 0 at the end.
  char16_t Peek() {
    SkipSpaces();
    return position_ < text_.size() ? text_[position_] : u'\0';
  }

  std::optional<double> ParseExpression(int depth) {
    std::optional<double> value = ParseTerm(depth);
    while (value.has_value()) {
      const char16_t next = Peek();
      const bool subtract = next == u'-' || next == kMinusSign;
      if (next != u'+' && !subtract) {
        break;
      }
      ++position_;
      const std::optional<double> right = ParseTerm(depth);
      if (!right.has_value()) {
        return std::nullopt;
      }
      ++binary_operations_;
      value = InRange(subtract ? *value - *right : *value + *right);
    }
    return value;
  }

  std::optional<double> ParseTerm(int depth) {
    std::optional<double> value = ParseFactor(depth);
    while (value.has_value()) {
      const char16_t next = Peek();
      const bool divide = next == u'/' || next == kDivisionSign;
      if (next != u'*' && next != kMultiplicationSign && !divide) {
        break;
      }
      ++position_;
      const std::optional<double> right = ParseFactor(depth);
      if (!right.has_value() || (divide && *right == 0.0)) {
        return std::nullopt;
      }
      ++binary_operations_;
      value = InRange(divide ? *value / *right : *value * *right);
    }
    return value;
  }

  std::optional<double> ParseFactor(int depth) {
    if (depth > kMaximumNestingDepth) {
      return std::nullopt;
    }
    const char16_t next = Peek();
    if (next == u'+' || next == u'-' || next == kMinusSign) {
      ++position_;
      const std::optional<double> value = ParseFactor(depth + 1);
      if (!value.has_value()) {
        return std::nullopt;
      }
      return next == u'+' ? *value : -*value;
    }
    if (next == u'(') {
      ++position_;
      const std::optional<double> value = ParseExpression(depth + 1);
      if (!value.has_value() || Peek() != u')') {
        return std::nullopt;
      }
      ++position_;
      return value;
    }
    return ParseNumber();
  }

  // digits [separator digits] or separator digits, one separator at most:
  // "1.000,5" and "1.2.3" are no numbers.
  std::optional<double> ParseNumber() {
    SkipSpaces();
    uint64_t mantissa = 0u;
    int digits = 0;
    int decimals = 0;
    bool seen_separator = false;
    for (; position_ < text_.size(); ++position_) {
      const char16_t character = text_[position_];
      if (IsDigit(character)) {
        if (++digits > kMaximumNumberDigits) {
          return std::nullopt;
        }
        mantissa = mantissa * 10u + static_cast<uint64_t>(character - u'0');
        decimals += seen_separator ? 1 : 0;
        continue;
      }
      if (character != u'.' && character != u',') {
        break;
      }
      if (seen_separator) {
        return std::nullopt;
      }
      seen_separator = true;
      uses_decimal_comma_ = uses_decimal_comma_ || character == u',';
    }
    if (digits == 0 || (seen_separator && decimals == 0)) {
      return std::nullopt;
    }
    return static_cast<double>(mantissa) / PowerOfTen(decimals);
  }

  const std::u16string_view text_;
  size_t position_ = 0u;
  int binary_operations_ = 0;
  bool uses_decimal_comma_ = false;
};

std::u16string DigitsOf(uint64_t value) {
  std::u16string digits;
  do {
    digits.insert(digits.begin(), static_cast<char16_t>(u'0' + value % 10u));
    value /= 10u;
  } while (value != 0u);
  return digits;
}

// Fixed notation, rounded to as many decimals as a double still carries (ten
// at most), without trailing zeros: 0.1+0.2 reads "0.3".
std::optional<std::u16string> FormatResult(double value, bool decimal_comma) {
  if (!InRange(value).has_value()) {
    return std::nullopt;
  }
  const double magnitude = std::fabs(value);
  uint64_t whole = static_cast<uint64_t>(std::floor(magnitude));
  const int whole_digits = static_cast<int>(DigitsOf(whole).size());
  const int decimals = whole == 0u
                           ? kMaximumResultDecimals
                           : std::min(kMaximumResultDecimals,
                                      kMaximumNumberDigits - whole_digits);
  const double scale = PowerOfTen(decimals);
  uint64_t fraction = static_cast<uint64_t>(
      std::llround((magnitude - static_cast<double>(whole)) * scale));
  if (fraction >= static_cast<uint64_t>(scale)) {
    fraction = 0u;
    ++whole;
  }

  std::u16string text = DigitsOf(whole);
  if (fraction != 0u) {
    std::u16string fraction_digits = DigitsOf(fraction);
    fraction_digits.insert(
        0u, static_cast<size_t>(decimals) - fraction_digits.size(), u'0');
    while (fraction_digits.back() == u'0') {
      fraction_digits.pop_back();
    }
    text.push_back(decimal_comma ? u',' : u'.');
    text.append(fraction_digits);
  }
  if (value < 0.0 && (whole != 0u || fraction != 0u)) {
    text.insert(text.begin(), u'-');
  }
  return text;
}

// Each host answered with a redirect to its owner's "new" page on
// 12 November 2026. Singular and plural forms are both registered.
constexpr auto kNewDocumentShortcuts = std::to_array<NewDocumentShortcut>({
    {"doc.new", u"Neues Google-Dokument", u"New Google Doc"},
    {"docs.new", u"Neues Google-Dokument", u"New Google Doc"},
    {"sheet.new", u"Neue Google-Tabelle", u"New Google Sheet"},
    {"sheets.new", u"Neue Google-Tabelle", u"New Google Sheet"},
    {"slide.new", u"Neue Google-Präsentation", u"New Google Slides deck"},
    {"slides.new", u"Neue Google-Präsentation", u"New Google Slides deck"},
    {"form.new", u"Neues Google-Formular", u"New Google Form"},
    {"forms.new", u"Neues Google-Formular", u"New Google Form"},
    {"site.new", u"Neue Google-Website", u"New Google Site"},
    {"sites.new", u"Neue Google-Website", u"New Google Site"},
    {"cal.new", u"Neuer Google-Kalendertermin", u"New Google Calendar event"},
    {"meet.new", u"Neues Google-Meet-Meeting", u"New Google Meet meeting"},
    {"note.new", u"Neue Google-Keep-Notiz", u"New Google Keep note"},
    {"keep.new", u"Neue Google-Keep-Notiz", u"New Google Keep note"},
    {"repo.new", u"Neues GitHub-Repository", u"New GitHub repository"},
    {"gist.new", u"Neuer GitHub-Gist", u"New GitHub gist"},
    {"word.new", u"Neues Word-Dokument", u"New Word document"},
    {"excel.new", u"Neue Excel-Arbeitsmappe", u"New Excel workbook"},
    {"powerpoint.new", u"Neue PowerPoint-Präsentation",
     u"New PowerPoint presentation"},
    {"figma.new", u"Neue Figma-Datei", u"New Figma file"},
    {"design.new", u"Neues Canva-Design", u"New Canva design"},
    {"notion.new", u"Neue Notion-Seite", u"New Notion page"},
    {"pen.new", u"Neuer CodePen", u"New CodePen pen"},
});

bool ConsumePrefix(std::string& text, std::string_view prefix) {
  if (!text.starts_with(prefix)) {
    return false;
  }
  text.erase(0u, prefix.size());
  return true;
}

}  // namespace

std::optional<std::u16string> EvaluateCalculatorInput(
    std::u16string_view input) {
  std::u16string_view expression = Trim(input);
  if (!expression.empty() && expression.back() == u'=') {
    expression.remove_suffix(1u);
  }
  if (expression.empty() || expression.size() > kMaximumExpressionLength) {
    return std::nullopt;
  }
  Parser parser(expression);
  const std::optional<double> value = parser.Parse();
  if (!value.has_value()) {
    return std::nullopt;
  }
  return FormatResult(*value, parser.uses_decimal_comma());
}

std::optional<NewDocumentShortcut> ResolveNewDocumentShortcut(
    std::u16string_view input) {
  const std::u16string_view trimmed = Trim(input);
  // The longest shortcut plus "https://" and "/" is far below this.
  if (trimmed.empty() || trimmed.size() > 64u) {
    return std::nullopt;
  }
  std::string host;
  host.reserve(trimmed.size());
  for (const char16_t character : trimmed) {
    if (character > 0x7f) {
      return std::nullopt;
    }
    const char ascii = static_cast<char>(character);
    host.push_back(ascii >= 'A' && ascii <= 'Z'
                       ? static_cast<char>(ascii - 'A' + 'a')
                       : ascii);
  }
  if (!ConsumePrefix(host, "https://")) {
    ConsumePrefix(host, "http://");
  }
  if (!host.empty() && host.back() == '/') {
    host.pop_back();
  }
  for (const NewDocumentShortcut& entry : kNewDocumentShortcuts) {
    if (entry.shortcut == host) {
      return entry;
    }
  }
  return std::nullopt;
}

}  // namespace ahoi
