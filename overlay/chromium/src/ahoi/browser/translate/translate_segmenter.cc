// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_segmenter.h"

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace ahoi::translate {

namespace {

// White space as the page script's /\s/ sees it, plus the zero-width space.
constexpr std::string_view kSpaces[] = {
    " ",            "\t",           "\n",           "\r",
    "\f",           "\v",           "\xC2\xA0",     "\xE1\x9A\x80",
    "\xE2\x80\x80", "\xE2\x80\x81", "\xE2\x80\x82", "\xE2\x80\x83",
    "\xE2\x80\x84", "\xE2\x80\x85", "\xE2\x80\x86", "\xE2\x80\x87",
    "\xE2\x80\x88", "\xE2\x80\x89", "\xE2\x80\x8A", "\xE2\x80\x8B",
    "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xAF", "\xE2\x81\x9F",
    "\xE3\x80\x80", "\xEF\xBB\xBF",
};

// Sentence ends that need no following space.
constexpr std::string_view kIdeographicStops[] = {
    "\xE3\x80\x82",  // 。
    "\xEF\xBC\x81",  // ！
    "\xEF\xBC\x9F",  // ？
};

size_t LeadingSpaceBytes(std::string_view text) {
  size_t offset = 0;
  bool found = true;
  while (found) {
    found = false;
    for (std::string_view space : kSpaces) {
      if (text.substr(offset).starts_with(space)) {
        offset += space.size();
        found = true;
        break;
      }
    }
  }
  return offset;
}

size_t TrailingSpaceBytes(std::string_view text) {
  size_t length = text.size();
  bool found = true;
  while (found) {
    found = false;
    for (std::string_view space : kSpaces) {
      if (text.substr(0, length).ends_with(space)) {
        length -= space.size();
        found = true;
        break;
      }
    }
  }
  return text.size() - length;
}

std::string_view Trimmed(std::string_view text) {
  const size_t leading = LeadingSpaceBytes(text);
  if (leading == text.size()) {
    return {};
  }
  return text.substr(leading,
                     text.size() - leading - TrailingSpaceBytes(text));
}

bool IsContinuationByte(char byte) {
  return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

// Decodes the code point at `*index` and moves past it. A malformed byte
// counts as U+FFFD and moves one byte.
char32_t NextCodePoint(std::string_view text, size_t* index) {
  const unsigned char lead = static_cast<unsigned char>(text[*index]);
  size_t length = 1;
  char32_t code_point = lead;
  if (lead >= 0xF0 && lead <= 0xF4) {
    length = 4;
    code_point = lead & 0x07;
  } else if (lead >= 0xE0) {
    length = 3;
    code_point = lead & 0x0F;
  } else if (lead >= 0xC2) {
    length = 2;
    code_point = lead & 0x1F;
  } else if (lead >= 0x80) {
    ++*index;
    return 0xFFFD;
  }
  if (*index + length > text.size()) {
    ++*index;
    return 0xFFFD;
  }
  for (size_t offset = 1; offset < length; ++offset) {
    const char byte = text[*index + offset];
    if (!IsContinuationByte(byte)) {
      ++*index;
      return 0xFFFD;
    }
    code_point = (code_point << 6) | (static_cast<unsigned char>(byte) & 0x3F);
  }
  *index += length;
  return code_point;
}

bool InRange(char32_t code_point, char32_t first, char32_t last) {
  return code_point >= first && code_point <= last;
}

// A coarse "is a letter" without ICU: the blocks that hold the letters of
// living scripts. It leaves out digits, punctuation (U+2000-U+2BFF, CJK
// punctuation), private-use glyphs of icon fonts and emoji.
bool IsLetter(char32_t code_point) {
  if (code_point < 0x80) {
    return InRange(code_point, 'A', 'Z') || InRange(code_point, 'a', 'z');
  }
  if (code_point == 0xAA || code_point == 0xB5 || code_point == 0xBA) {
    return true;
  }
  if (code_point == 0xD7 || code_point == 0xF7 || code_point == 0xFFFD) {
    return false;
  }
  return InRange(code_point, 0x00C0, 0x1FFF) ||
         InRange(code_point, 0x2C00, 0x2DFF) ||
         InRange(code_point, 0x3040, 0x31FF) ||
         InRange(code_point, 0x3400, 0x4DBF) ||
         InRange(code_point, 0x4E00, 0xD7FF) ||
         InRange(code_point, 0xF900, 0xFDFF) ||
         InRange(code_point, 0xFE70, 0xFEFE) ||
         InRange(code_point, 0xFF21, 0xFF3A) ||
         InRange(code_point, 0xFF41, 0xFF5A) ||
         InRange(code_point, 0xFF66, 0xFFDC) ||
         InRange(code_point, 0x10000, 0x1CFFF) ||
         InRange(code_point, 0x20000, 0x3FFFF);
}

bool IsAsciiSpace(char byte) {
  return byte == ' ' || byte == '\n' || byte == '\t' || byte == '\r';
}

bool IsSentenceStop(char byte) {
  return byte == '.' || byte == '!' || byte == '?';
}

// True when a sentence ends right before byte `cut` of `text`, with
// 0 < cut < text.size(): after a line break, between a full stop and the
// space that follows it, or after that space.
bool SentenceEndsBefore(std::string_view text, size_t cut) {
  if (text[cut - 1] == '\n') {
    return true;
  }
  if (IsSentenceStop(text[cut - 1]) && IsAsciiSpace(text[cut])) {
    return true;
  }
  if (cut >= 2 && IsAsciiSpace(text[cut - 1]) &&
      IsSentenceStop(text[cut - 2])) {
    return true;
  }
  const std::string_view head = text.substr(0, cut);
  for (std::string_view stop : kIdeographicStops) {
    if (head.ends_with(stop)) {
      return true;
    }
  }
  return false;
}

// Where to cut a text longer than `max` bytes: after the last sentence that
// still fits, else at the last space, else between two characters.
size_t CutPosition(std::string_view text, size_t max) {
  for (size_t cut = max; cut > 0; --cut) {
    if (SentenceEndsBefore(text, cut)) {
      return cut;
    }
  }
  for (size_t cut = max; cut > 0; --cut) {
    if (IsAsciiSpace(text[cut - 1]) || IsAsciiSpace(text[cut])) {
      return cut;
    }
  }
  size_t cut = max;
  while (cut > 0 && IsContinuationByte(text[cut])) {
    --cut;
  }
  return cut == 0 ? max : cut;
}

// Consecutive pieces of at most `max` bytes that add up to `text`.
std::vector<std::string_view> SplitLongText(std::string_view text,
                                            size_t max) {
  std::vector<std::string_view> pieces;
  while (text.size() > max) {
    const size_t cut = CutPosition(text, max);
    pieces.push_back(text.substr(0, cut));
    text.remove_prefix(cut);
  }
  if (!text.empty()) {
    pieces.push_back(text);
  }
  return pieces;
}

}  // namespace

bool HasTranslatableText(std::string_view text) {
  size_t index = 0;
  while (index < text.size()) {
    if (IsLetter(NextCodePoint(text, &index))) {
      return true;
    }
  }
  return false;
}

TranslationPlan::TranslationPlan() = default;
TranslationPlan::TranslationPlan(TranslationPlan&&) = default;
TranslationPlan& TranslationPlan::operator=(TranslationPlan&&) = default;
TranslationPlan::~TranslationPlan() = default;

// static
TranslationPlan TranslationPlan::Build(const std::vector<PageTextNode>& nodes,
                                       const SegmentLimits& limits) {
  TranslationPlan plan;
  std::unordered_map<std::string, size_t> known_segments;
  const size_t max_segment = std::max<size_t>(limits.max_segment_bytes, 16);

  const auto append_literal = [](Node& node, std::string_view text) {
    if (text.empty()) {
      return;
    }
    if (!node.parts.empty() && !node.parts.back().segment) {
      node.parts.back().literal.append(text);
    } else {
      node.parts.push_back({std::string(text), std::nullopt});
    }
  };

  for (const PageTextNode& source : nodes) {
    Node node;
    node.id = source.id;
    bool has_segment = false;
    for (std::string_view piece : SplitLongText(source.text, max_segment)) {
      const std::string_view core = Trimmed(piece);
      if (!HasTranslatableText(core)) {
        append_literal(node, piece);
        continue;
      }
      const size_t leading = LeadingSpaceBytes(piece);
      append_literal(node, piece.substr(0, leading));
      const auto [found, inserted] =
          known_segments.try_emplace(std::string(core), plan.segments_.size());
      if (inserted) {
        plan.segments_.emplace_back(core);
      }
      node.parts.push_back({std::string(), found->second});
      append_literal(node, piece.substr(leading + core.size()));
      has_segment = true;
    }
    if (has_segment) {
      plan.nodes_.push_back(std::move(node));
    }
  }
  plan.translations_.resize(plan.segments_.size());

  const size_t max_count = std::max<size_t>(limits.max_batch_segments, 1);
  std::vector<size_t> batch_of_segment(plan.segments_.size());
  size_t batch_bytes = 0;
  for (size_t index = 0; index < plan.segments_.size(); ++index) {
    const size_t bytes = plan.segments_[index].size();
    if (plan.batches_.empty() ||
        plan.batches_.back().segment_count >= max_count ||
        batch_bytes + bytes > limits.max_batch_bytes) {
      plan.batches_.push_back({index, 0, {}});
      batch_bytes = 0;
    }
    ++plan.batches_.back().segment_count;
    batch_bytes += bytes;
    batch_of_segment[index] = plan.batches_.size() - 1;
  }
  for (size_t index = 0; index < plan.nodes_.size(); ++index) {
    for (const Part& part : plan.nodes_[index].parts) {
      if (!part.segment) {
        continue;
      }
      std::vector<size_t>& users =
          plan.batches_[batch_of_segment[*part.segment]].nodes;
      if (users.empty() || users.back() != index) {
        users.push_back(index);
      }
    }
  }
  return plan;
}

std::vector<std::string> TranslationPlan::BatchTexts(size_t batch) const {
  if (batch >= batches_.size()) {
    return {};
  }
  const auto first = segments_.begin() + batches_[batch].first_segment;
  return std::vector<std::string>(first,
                                  first + batches_[batch].segment_count);
}

std::vector<PageTextNode> TranslationPlan::Complete(
    size_t batch,
    const std::vector<std::string>& translations) {
  std::vector<PageTextNode> finished;
  if (batch >= batches_.size()) {
    return finished;
  }
  const Batch& current = batches_[batch];
  for (size_t offset = 0; offset < current.segment_count; ++offset) {
    const size_t index = current.first_segment + offset;
    const std::string_view answer =
        offset < translations.size() ? Trimmed(translations[offset])
                                     : std::string_view();
    translations_[index] =
        answer.empty() ? segments_[index] : std::string(answer);
  }

  for (size_t node_index : current.nodes) {
    Node& node = nodes_[node_index];
    if (node.done) {
      continue;
    }
    const bool complete =
        std::ranges::all_of(node.parts, [this](const Part& part) {
          return !part.segment || translations_[*part.segment].has_value();
        });
    if (!complete) {
      continue;
    }
    node.done = true;
    std::string original;
    std::string translated;
    for (const Part& part : node.parts) {
      if (part.segment) {
        original += segments_[*part.segment];
        translated += *translations_[*part.segment];
      } else {
        original += part.literal;
        translated += part.literal;
      }
    }
    if (translated != original) {
      finished.push_back({node.id, std::move(translated)});
    }
  }
  return finished;
}

std::string TranslationPlan::LanguageSample(size_t max_bytes) const {
  std::vector<size_t> order(segments_.size());
  std::iota(order.begin(), order.end(), size_t{0});
  std::ranges::stable_sort(order, [this](size_t left, size_t right) {
    return segments_[left].size() > segments_[right].size();
  });

  std::string sample;
  for (size_t index : order) {
    const std::string& segment = segments_[index];
    const size_t separator = sample.empty() ? 0 : 1;
    if (sample.size() + separator + segment.size() <= max_bytes) {
      if (separator) {
        sample += '\n';
      }
      sample += segment;
      continue;
    }
    if (!sample.empty()) {
      continue;
    }
    // The longest text alone is too long: take its beginning.
    size_t cut = max_bytes;
    while (cut > 0 && IsContinuationByte(segment[cut])) {
      --cut;
    }
    sample.assign(segment, 0, cut);
    break;
  }
  return sample;
}

}  // namespace ahoi::translate
