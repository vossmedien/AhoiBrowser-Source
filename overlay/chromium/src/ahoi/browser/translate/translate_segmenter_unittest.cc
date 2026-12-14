// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_segmenter.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

using Nodes = std::vector<PageTextNode>;
using Texts = std::vector<std::string>;

// Answers every text with "<text>" so a test can see what was translated.
Texts Bracketed(const Texts& texts) {
  Texts answers;
  for (const std::string& text : texts) {
    answers.push_back("<" + text + ">");
  }
  return answers;
}

Nodes TranslateAll(TranslationPlan& plan) {
  Nodes finished;
  for (size_t batch = 0; batch < plan.batch_count(); ++batch) {
    for (PageTextNode& node :
         plan.Complete(batch, Bracketed(plan.BatchTexts(batch)))) {
      finished.push_back(std::move(node));
    }
  }
  return finished;
}

TEST(TranslateSegmenterTest, LettersOfAnyScriptAreTranslatable) {
  EXPECT_TRUE(HasTranslatableText("Read more"));
  EXPECT_TRUE(HasTranslatableText("Über uns"));
  EXPECT_TRUE(HasTranslatableText("日本語"));
  EXPECT_TRUE(HasTranslatableText("Ελληνικά"));
  EXPECT_TRUE(HasTranslatableText("한국어"));
  EXPECT_TRUE(HasTranslatableText("12 items"));
}

TEST(TranslateSegmenterTest, NumbersSymbolsAndIconGlyphsAreNot) {
  EXPECT_FALSE(HasTranslatableText(""));
  EXPECT_FALSE(HasTranslatableText("   "));
  EXPECT_FALSE(HasTranslatableText("12,345.67"));
  EXPECT_FALSE(HasTranslatableText("→ • — … ×"));
  EXPECT_FALSE(HasTranslatableText("©2026"));
  EXPECT_FALSE(HasTranslatableText("😀👍"));
  // U+E900, a private-use glyph as icon fonts use them.
  EXPECT_FALSE(HasTranslatableText("\xEE\xA4\x80"));
  // Malformed UTF-8 is no letter and does not run past the end.
  EXPECT_FALSE(HasTranslatableText("\xE3\x81"));
  EXPECT_FALSE(HasTranslatableText("\xFF\xFE"));
}

TEST(TranslateSegmenterTest, KeepsSurroundingWhiteSpaceOfANode) {
  TranslationPlan plan = TranslationPlan::Build({
      {1, "  Read more "},
      {2, "\n\tPrivacy\xC2\xA0"},
      {3, "\xE3\x80\x80Next\xE2\x80\x8B"},
  });
  EXPECT_EQ(Texts({"Read more", "Privacy", "Next"}), plan.BatchTexts(0));
  EXPECT_EQ(Nodes({
                {1, "  <Read more> "},
                {2, "\n\t<Privacy>\xC2\xA0"},
                {3, "\xE3\x80\x80<Next>\xE2\x80\x8B"},
            }),
            TranslateAll(plan));
}

TEST(TranslateSegmenterTest, LeavesOutNodesWithoutLetters) {
  TranslationPlan plan = TranslationPlan::Build({
      {1, "   "},
      {2, "42"},
      {3, "Home"},
      {4, " | "},
  });
  EXPECT_EQ(1u, plan.segment_count());
  EXPECT_EQ(Nodes({{3, "<Home>"}}), TranslateAll(plan));
}

TEST(TranslateSegmenterTest, TranslatesARepeatedTextOnce) {
  TranslationPlan plan = TranslationPlan::Build({
      {1, "Share"},
      {2, "Comment"},
      {3, " Share "},
      {4, "Share"},
  });
  EXPECT_EQ(Texts({"Share", "Comment"}), plan.BatchTexts(0));
  EXPECT_EQ(Nodes({
                {1, "<Share>"},
                {2, "<Comment>"},
                {3, " <Share> "},
                {4, "<Share>"},
            }),
            TranslateAll(plan));
}

TEST(TranslateSegmenterTest, FillsBatchesUpToTheSegmentLimit) {
  Nodes nodes;
  for (int id = 1; id <= 5; ++id) {
    nodes.push_back({id, "Text " + std::string(1, 'a' + id)});
  }
  SegmentLimits limits;
  limits.max_batch_segments = 2;
  TranslationPlan plan = TranslationPlan::Build(nodes, limits);
  ASSERT_EQ(3u, plan.batch_count());
  EXPECT_EQ(2u, plan.BatchTexts(0).size());
  EXPECT_EQ(2u, plan.BatchTexts(1).size());
  EXPECT_EQ(Texts({"Text f"}), plan.BatchTexts(2));
  EXPECT_TRUE(plan.BatchTexts(3).empty());
}

TEST(TranslateSegmenterTest, FillsBatchesUpToTheByteLimit) {
  SegmentLimits limits;
  limits.max_batch_bytes = 20;
  TranslationPlan plan = TranslationPlan::Build(
      {{1, "twelve bytes"}, {2, "eleven byte"}, {3, "short"}}, limits);
  ASSERT_EQ(2u, plan.batch_count());
  EXPECT_EQ(Texts({"twelve bytes"}), plan.BatchTexts(0));
  EXPECT_EQ(Texts({"eleven byte", "short"}), plan.BatchTexts(1));
}

TEST(TranslateSegmenterTest, ATextLongerThanABatchStillGetsItsOwnBatch) {
  SegmentLimits limits;
  limits.max_batch_bytes = 8;
  TranslationPlan plan = TranslationPlan::Build(
      {{1, "a text beyond the batch limit"}, {2, "tiny"}}, limits);
  ASSERT_EQ(2u, plan.batch_count());
  EXPECT_EQ(Texts({"a text beyond the batch limit"}), plan.BatchTexts(0));
}

TEST(TranslateSegmenterTest, CutsALongNodeAtSentenceEnds) {
  const std::string text =
      "First sentence here. Second sentence here! Third one? Last words";
  SegmentLimits limits;
  limits.max_segment_bytes = 24;
  TranslationPlan plan = TranslationPlan::Build({{7, " " + text + "\n"}},
                                                limits);
  // The rest after the second cut fits and stays one text.
  EXPECT_EQ(Texts({"First sentence here.", "Second sentence here!",
                   "Third one? Last words"}),
            plan.BatchTexts(0));
  EXPECT_EQ(Nodes({{7, " <First sentence here.> <Second sentence here!> "
                       "<Third one? Last words>\n"}}),
            TranslateAll(plan));
}

TEST(TranslateSegmenterTest, CutsBetweenAFullStopAndItsSpace) {
  SegmentLimits limits;
  limits.max_segment_bytes = 16;
  // The first sentence is exactly 16 bytes; the space after it stays.
  TranslationPlan plan =
      TranslationPlan::Build({{1, "Sixteen bytes a. Then more."}}, limits);
  EXPECT_EQ(Texts({"Sixteen bytes a.", "Then more."}), plan.BatchTexts(0));
  EXPECT_EQ(Nodes({{1, "<Sixteen bytes a.> <Then more.>"}}),
            TranslateAll(plan));
}

TEST(TranslateSegmenterTest, CutsIdeographicTextAfterItsFullStops) {
  // Two sentences of 15 bytes each, no space between them.
  const std::string first = "これは文\xE3\x80\x82";
  const std::string second = "次の文だ\xE3\x80\x82";
  SegmentLimits limits;
  limits.max_segment_bytes = 16;
  TranslationPlan plan =
      TranslationPlan::Build({{1, first + second}}, limits);
  EXPECT_EQ(Texts({first, second}), plan.BatchTexts(0));
}

TEST(TranslateSegmenterTest, CutsWithoutSentenceEndAtSpacesThenCharacters) {
  SegmentLimits limits;
  limits.max_segment_bytes = 16;
  TranslationPlan words = TranslationPlan::Build(
      {{1, "alpha beta gamma delta epsilon"}}, limits);
  EXPECT_EQ(Texts({"alpha beta gamma", "delta epsilon"}),
            words.BatchTexts(0));
  EXPECT_EQ(Nodes({{1, "<alpha beta gamma> <delta epsilon>"}}),
            TranslateAll(words));

  // Seven three-byte characters: a cut never lands inside one.
  const std::string kana = "あいうえおかき";
  TranslationPlan unbroken = TranslationPlan::Build({{2, kana}}, limits);
  EXPECT_EQ(Texts({"あいうえお", "かき"}), unbroken.BatchTexts(0));
}

TEST(TranslateSegmenterTest, ANodeIsCompleteOnlyWithAllItsBatches) {
  SegmentLimits limits;
  limits.max_segment_bytes = 16;
  limits.max_batch_segments = 1;
  TranslationPlan plan = TranslationPlan::Build(
      {{1, "One sentence. Two sentence."}, {2, "Solo"}}, limits);
  ASSERT_EQ(3u, plan.batch_count());
  EXPECT_TRUE(plan.Complete(0, {"Eins."}).empty());
  EXPECT_EQ(Nodes({{1, "Eins. Zwei."}}), plan.Complete(1, {"Zwei."}));
  EXPECT_EQ(Nodes({{2, "Allein"}}), plan.Complete(2, {"Allein"}));
  // A repeated answer changes nothing.
  EXPECT_TRUE(plan.Complete(1, {"Anders."}).empty());
}

TEST(TranslateSegmenterTest, CompletesInAnyBatchOrder) {
  SegmentLimits limits;
  limits.max_batch_segments = 1;
  TranslationPlan plan =
      TranslationPlan::Build({{1, "Yes"}, {2, "No"}, {3, "Yes"}}, limits);
  ASSERT_EQ(2u, plan.batch_count());
  EXPECT_EQ(Nodes({{2, "Nein"}}), plan.Complete(1, {"Nein"}));
  EXPECT_EQ(Nodes({{1, "Ja"}, {3, "Ja"}}), plan.Complete(0, {"Ja"}));
}

TEST(TranslateSegmenterTest, AMissingOrEmptyAnswerKeepsTheOriginal) {
  TranslationPlan plan = TranslationPlan::Build(
      {{1, "Alpha"}, {2, " Beta "}, {3, "Gamma"}, {4, "Delta"}});
  // Three answers for four texts: unchanged nodes are not reported.
  EXPECT_EQ(Nodes({{1, "Eins"}}), plan.Complete(0, {"Eins", "", "  "}));
  EXPECT_TRUE(plan.Complete(9, {"x"}).empty());
}

TEST(TranslateSegmenterTest, AnAnswerNeverAddsWhiteSpaceOfItsOwn) {
  TranslationPlan plan = TranslationPlan::Build({{1, " Hello "}});
  EXPECT_EQ(Nodes({{1, " Hallo "}}), plan.Complete(0, {"  Hallo\n"}));
}

TEST(TranslateSegmenterTest, AnUnchangedTranslationIsNotWrittenBack) {
  TranslationPlan plan = TranslationPlan::Build({{1, "OK"}, {2, "Cancel"}});
  EXPECT_EQ(Nodes({{2, "Abbrechen"}}), plan.Complete(0, {"OK", "Abbrechen"}));
}

TEST(TranslateSegmenterTest, AnEmptyPageHasNothingToDo) {
  TranslationPlan plan = TranslationPlan::Build({{1, " "}, {2, "2026"}});
  EXPECT_EQ(0u, plan.segment_count());
  EXPECT_EQ(0u, plan.batch_count());
  EXPECT_TRUE(plan.LanguageSample(100).empty());
  EXPECT_TRUE(plan.Complete(0, {}).empty());
}

TEST(TranslateSegmenterTest, LanguageSamplePrefersRunningText) {
  TranslationPlan plan = TranslationPlan::Build({
      {1, "Home"},
      {2, "A long paragraph of running text."},
      {3, "Login"},
      {4, "Another sentence."},
  });
  EXPECT_EQ("A long paragraph of running text.\nAnother sentence.\nLogin",
            plan.LanguageSample(57));
  // The second sentence no longer fits; a shorter text still does.
  EXPECT_EQ("A long paragraph of running text.\nLogin",
            plan.LanguageSample(40));
}

TEST(TranslateSegmenterTest, LanguageSampleCutsBetweenCharacters) {
  TranslationPlan plan = TranslationPlan::Build({{1, "あいうえお"}});
  EXPECT_EQ("あい", plan.LanguageSample(8));
  EXPECT_TRUE(plan.LanguageSample(0).empty());
}

}  // namespace
}  // namespace ahoi::translate
