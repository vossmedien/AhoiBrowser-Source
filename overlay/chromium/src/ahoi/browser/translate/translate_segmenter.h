// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_TRANSLATE_SEGMENTER_H_
#define AHOI_BROWSER_TRANSLATE_TRANSLATE_SEGMENTER_H_

#include <stddef.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ahoi::translate {

// Turns the text nodes of a page into the texts a translator is asked for,
// and the translator's answers back into complete node texts. It reads
// nothing but the strings it is given and uses only the standard library, so
// the same sources and tests also build without a Chromium tree. All text is
// UTF-8.

// One text node of the page, named by the id the page script gave it.
struct PageTextNode {
  int id = 0;
  std::string text;

  bool operator==(const PageTextNode&) const = default;
};

struct SegmentLimits {
  // A node whose text is longer is cut at sentence ends, then at spaces.
  size_t max_segment_bytes = 1200;
  // One request to the translator carries at most this much.
  size_t max_batch_segments = 48;
  size_t max_batch_bytes = 6000;
};

// True when `text` contains a letter of any script. Numbers, punctuation,
// symbols, emoji and icon-font glyphs alone are not worth a translation.
bool HasTranslatableText(std::string_view text);

class TranslationPlan {
 public:
  // The surrounding white space of every node stays where it is: the
  // translator only sees the trimmed text, because it drops white space at
  // both ends, and "Read more " must not lose the space before the next link.
  // The same text in several nodes is translated once.
  static TranslationPlan Build(const std::vector<PageTextNode>& nodes,
                               const SegmentLimits& limits = {});

  TranslationPlan(TranslationPlan&&);
  TranslationPlan& operator=(TranslationPlan&&);
  ~TranslationPlan();

  // Distinct texts to translate, over all batches.
  size_t segment_count() const { return segments_.size(); }
  size_t batch_count() const { return batches_.size(); }

  // The texts of one batch, in the order the translator must answer them.
  std::vector<std::string> BatchTexts(size_t batch) const;

  // Records the answers for one batch and returns every node whose text is
  // now complete and differs from the original, in page order. An empty or
  // missing answer keeps the original wording of that text.
  std::vector<PageTextNode> Complete(
      size_t batch,
      const std::vector<std::string>& translations);

  // Up to `max_bytes` of the page's own wording for language detection,
  // longer passages first: running text names the language of a page more
  // reliably than the labels of its navigation.
  std::string LanguageSample(size_t max_bytes) const;

 private:
  // A node is the concatenation of its parts: white space and untranslatable
  // text verbatim, everything else by reference to a segment.
  struct Part {
    std::string literal;
    std::optional<size_t> segment;
  };
  struct Node {
    int id = 0;
    std::vector<Part> parts;
    bool done = false;
  };
  struct Batch {
    size_t first_segment = 0;
    size_t segment_count = 0;
    // Indexes into `nodes_` that use a segment of this batch, ascending.
    std::vector<size_t> nodes;
  };

  TranslationPlan();

  std::vector<std::string> segments_;
  std::vector<std::optional<std::string>> translations_;
  std::vector<Node> nodes_;
  std::vector<Batch> batches_;
};

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_TRANSLATE_SEGMENTER_H_
