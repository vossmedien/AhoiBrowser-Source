// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/page_translator.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

using Kind = TranslationIssue::Kind;
using State = PageTranslator::State;

class FakePage : public PageTextClient {
 public:
  void ExtractText(ExtractCallback callback) override {
    ++extractions;
    if (hold) {
      pending = std::move(callback);
      return;
    }
    if (!readable) {
      std::move(callback).Run(std::nullopt);
      return;
    }
    PageText text;
    text.language_hint = language_hint;
    text.nodes = nodes;
    std::move(callback).Run(std::move(text));
  }

  void ApplyTranslation(const std::vector<PageTextNode>& updates) override {
    applied.push_back(updates);
  }

  void RestoreText() override { ++restores; }

  std::vector<PageTextNode> nodes;
  std::string language_hint = "en-GB";
  bool readable = true;
  // Keep the answer back, as a page does that is on its way out.
  bool hold = false;
  ExtractCallback pending;

  int extractions = 0;
  int restores = 0;
  std::vector<std::vector<PageTextNode>> applied;
};

// Translates "text" to "de:text".
class FakeBridge : public TranslateBridge {
 public:
  void Prepare(const std::string& sample,
               const std::string& language_hint,
               const std::string& target_language,
               PrepareCallback callback) override {
    samples.push_back(sample);
    hint = language_hint;
    target = target_language;
    std::move(callback).Run(prepared);
  }

  void Translate(const std::string& source_language,
                 const std::string& target_language,
                 const std::vector<std::string>& texts,
                 TranslateCallback callback) override {
    source = source_language;
    target = target_language;
    batches.push_back(texts);
    pending = std::move(callback);
    if (!hold) {
      Release();
    }
  }

  // Answers the request that is waiting.
  void Release() {
    TranslatedTexts result;
    if (batches.size() == failing_batch) {
      result.error = failure;
    } else {
      for (const std::string& text : batches.back()) {
        result.texts.push_back("de:" + text);
      }
    }
    std::move(pending).Run(std::move(result));
  }

  PreparedTranslation prepared{TranslateError::kNone, "en",
                               LanguagePairStatus::kInstalled};
  bool hold = false;
  // The request with this number (from 1) fails with `failure`.
  size_t failing_batch = 0;
  TranslateError failure = TranslateError::kFailed;

  std::vector<std::string> samples;
  std::string hint;
  std::string source;
  std::string target;
  std::vector<std::vector<std::string>> batches;
  TranslateCallback pending;
};

class Recorder : public PageTranslator::Observer {
 public:
  explicit Recorder(PageTranslator* translator) : translator_(translator) {}

  void OnPageTranslationChanged() override {
    states.push_back(translator_->state());
  }
  void OnPageTranslationIssue(const TranslationIssue& issue) override {
    issues.push_back(issue);
  }
  void OnPageTranslatorDestroyed() override {
    translator_ = nullptr;
    destroyed = true;
  }

  std::vector<State> states;
  std::vector<TranslationIssue> issues;
  bool destroyed = false;

 private:
  raw_ptr<PageTranslator> translator_;
};

struct Harness {
  Harness() { translator.AddObserver(&recorder); }
  ~Harness() { translator.RemoveObserver(&recorder); }

  // Fifty distinct sentences: one full request of 48 and a second of two.
  void FillTwoBatches() {
    for (int id = 1; id <= 50; ++id) {
      page.nodes.push_back({id, "Sentence " + std::to_string(id) + "."});
    }
  }

  // The one issue reported so far.
  Kind OnlyIssue() const {
    EXPECT_EQ(1u, recorder.issues.size());
    return recorder.issues.empty() ? Kind::kFailed : recorder.issues[0].kind;
  }

  FakePage page;
  FakeBridge bridge;
  PageTranslator translator{&bridge, &page};
  Recorder recorder{&translator};
};

TEST(PageTranslatorTest, TranslatesAPageRequestByRequest) {
  Harness h;
  h.FillTwoBatches();
  h.bridge.hold = true;

  h.translator.Translate("de-DE");
  EXPECT_EQ(State::kWorking, h.translator.state());
  EXPECT_EQ(1, h.page.extractions);
  EXPECT_EQ("en", h.bridge.hint);
  EXPECT_EQ("de", h.bridge.target);
  ASSERT_EQ(1u, h.bridge.batches.size());
  EXPECT_EQ(48u, h.bridge.batches[0].size());
  EXPECT_EQ("Sentence 1.", h.bridge.batches[0][0]);
  EXPECT_TRUE(h.page.applied.empty());

  // The top of the page is written while the rest is still on its way.
  h.bridge.Release();
  EXPECT_EQ(State::kWorking, h.translator.state());
  ASSERT_EQ(1u, h.page.applied.size());
  ASSERT_EQ(48u, h.page.applied[0].size());
  EXPECT_EQ((PageTextNode{1, "de:Sentence 1."}), h.page.applied[0][0]);
  ASSERT_EQ(2u, h.bridge.batches.size());
  EXPECT_EQ(2u, h.bridge.batches[1].size());

  h.bridge.Release();
  EXPECT_EQ(State::kTranslated, h.translator.state());
  ASSERT_EQ(2u, h.page.applied.size());
  EXPECT_EQ((std::vector<PageTextNode>{{49, "de:Sentence 49."},
                                       {50, "de:Sentence 50."}}),
            h.page.applied[1]);
  EXPECT_EQ("en", h.bridge.source);
  EXPECT_EQ((std::vector<State>{State::kWorking, State::kTranslated}),
            h.recorder.states);
  EXPECT_TRUE(h.recorder.issues.empty());
  EXPECT_EQ(0, h.page.restores);
}

TEST(PageTranslatorTest, KeepsTheWhiteSpaceAroundATextAndTranslatesTheTitle) {
  Harness h;
  h.page.nodes = {{0, "Title"}, {1, " Hello world. "}, {2, "42"}};

  h.translator.Translate("de");
  EXPECT_EQ(State::kTranslated, h.translator.state());
  ASSERT_EQ(1u, h.bridge.samples.size());
  EXPECT_FALSE(h.bridge.samples[0].empty());
  ASSERT_EQ(1u, h.page.applied.size());
  EXPECT_EQ((std::vector<PageTextNode>{{0, "de:Title"},
                                       {1, " de:Hello world. "}}),
            h.page.applied[0]);
}

TEST(PageTranslatorTest, ShowOriginalPutsTheTextBackAndAllowsAnotherRun) {
  Harness h;
  h.page.nodes = {{1, "Hello"}};
  h.translator.Translate("de");
  ASSERT_EQ(State::kTranslated, h.translator.state());

  h.translator.ShowOriginal();
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_EQ(1, h.page.restores);
  EXPECT_EQ((std::vector<State>{State::kWorking, State::kTranslated,
                                State::kIdle}),
            h.recorder.states);

  h.translator.ShowOriginal();
  EXPECT_EQ(1, h.page.restores);

  h.translator.Translate("de");
  EXPECT_EQ(State::kTranslated, h.translator.state());
  EXPECT_EQ(2, h.page.extractions);
}

TEST(PageTranslatorTest, ACancelledTranslationIgnoresTheAnswerStillComing) {
  Harness h;
  h.FillTwoBatches();
  h.bridge.hold = true;
  h.translator.Translate("de");
  ASSERT_EQ(1u, h.bridge.batches.size());

  h.translator.ShowOriginal();
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_EQ(1, h.page.restores);

  h.bridge.Release();
  EXPECT_TRUE(h.page.applied.empty());
  EXPECT_EQ(1u, h.bridge.batches.size());
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_TRUE(h.recorder.issues.empty());
}

TEST(PageTranslatorTest, IgnoresASecondRequestWhileOneIsRunning) {
  Harness h;
  h.page.nodes = {{1, "Hello"}};
  h.bridge.hold = true;
  h.translator.Translate("de");
  h.translator.Translate("fr");
  EXPECT_EQ(1, h.page.extractions);
  EXPECT_EQ("de", h.bridge.target);

  h.bridge.Release();
  h.translator.Translate("fr");
  EXPECT_EQ(1, h.page.extractions);
  EXPECT_EQ(State::kTranslated, h.translator.state());
}

TEST(PageTranslatorTest, APageInTheTargetLanguageIsLeftAlone) {
  Harness h;
  h.page.nodes = {{1, "Hallo Welt"}};
  // macOS reports a language paired with itself as unsupported.
  h.bridge.prepared = {TranslateError::kNone, "de",
                       LanguagePairStatus::kUnsupported};

  h.translator.Translate("de-AT");
  EXPECT_EQ(Kind::kSameLanguage, h.OnlyIssue());
  EXPECT_EQ("de", h.recorder.issues[0].source_language);
  EXPECT_EQ("de", h.recorder.issues[0].target_language);
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_TRUE(h.bridge.batches.empty());
  EXPECT_TRUE(h.page.applied.empty());
  EXPECT_EQ((std::vector<State>{State::kWorking, State::kIdle}),
            h.recorder.states);
}

TEST(PageTranslatorTest, NamesAMissingLanguagePackWithoutTranslating) {
  Harness h;
  h.page.nodes = {{1, "こんにちは"}};
  h.bridge.prepared = {TranslateError::kNone, "ja",
                       LanguagePairStatus::kDownloadable};

  h.translator.Translate("de");
  EXPECT_EQ(Kind::kLanguagePackMissing, h.OnlyIssue());
  EXPECT_EQ("ja", h.recorder.issues[0].source_language);
  EXPECT_EQ("de", h.recorder.issues[0].target_language);
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_TRUE(h.bridge.batches.empty());
}

TEST(PageTranslatorTest, NamesLanguagesTheSystemCannotTranslate) {
  Harness h;
  h.page.nodes = {{1, "Καλημέρα"}};
  h.bridge.prepared = {TranslateError::kNone, "el",
                       LanguagePairStatus::kUnsupported};

  h.translator.Translate("de");
  EXPECT_EQ(Kind::kUnsupportedLanguages, h.OnlyIssue());
  EXPECT_EQ("el", h.recorder.issues[0].source_language);
  EXPECT_TRUE(h.bridge.batches.empty());
}

TEST(PageTranslatorTest, APageWithoutTextNeedsNoTranslator) {
  Harness h;
  h.page.nodes = {{1, "2026"}, {2, " \n "}};

  h.translator.Translate("de");
  EXPECT_EQ(Kind::kNoText, h.OnlyIssue());
  EXPECT_TRUE(h.bridge.samples.empty());
  EXPECT_EQ(State::kIdle, h.translator.state());
}

TEST(PageTranslatorTest, TextInNoRecognisableLanguageCountsAsNoText) {
  Harness h;
  h.page.nodes = {{1, "Lorem"}};
  h.bridge.prepared.error = TranslateError::kLanguageUnknown;

  h.translator.Translate("de");
  EXPECT_EQ(Kind::kNoText, h.OnlyIssue());
  EXPECT_TRUE(h.bridge.batches.empty());
}

TEST(PageTranslatorTest, FailsWhenThePageOrTheTranslatorCannotBeAsked) {
  {
    Harness h;
    h.page.readable = false;
    h.translator.Translate("de");
    EXPECT_EQ(Kind::kFailed, h.OnlyIssue());
    EXPECT_TRUE(h.bridge.samples.empty());
  }
  {
    // The bridge library is missing: every request fails.
    Harness h;
    h.page.nodes = {{1, "Hello"}};
    h.bridge.prepared.error = TranslateError::kFailed;
    h.translator.Translate("de");
    EXPECT_EQ(Kind::kFailed, h.OnlyIssue());
    EXPECT_EQ(State::kIdle, h.translator.state());
  }
  {
    Harness h;
    h.page.nodes = {{1, "Hello"}};
    h.translator.Translate("not a language");
    EXPECT_EQ(Kind::kFailed, h.OnlyIssue());
    EXPECT_EQ(0, h.page.extractions);
  }
}

TEST(PageTranslatorTest, AFailureMidwayPutsTheOriginalBack) {
  Harness h;
  h.FillTwoBatches();
  h.bridge.failing_batch = 2;
  h.bridge.failure = TranslateError::kLanguagePackMissing;

  h.translator.Translate("de");
  EXPECT_EQ(Kind::kLanguagePackMissing, h.OnlyIssue());
  EXPECT_EQ("en", h.recorder.issues[0].source_language);
  EXPECT_EQ(1u, h.page.applied.size());
  EXPECT_EQ(1, h.page.restores);
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_EQ((std::vector<State>{State::kWorking, State::kIdle}),
            h.recorder.states);
}

TEST(PageTranslatorTest, ARequestWithNothingToTranslateDoesNotStopThePage) {
  Harness h;
  h.FillTwoBatches();
  h.bridge.failing_batch = 1;
  h.bridge.failure = TranslateError::kNothingToTranslate;

  h.translator.Translate("de");
  EXPECT_EQ(State::kTranslated, h.translator.state());
  ASSERT_EQ(1u, h.page.applied.size());
  EXPECT_EQ(2u, h.page.applied[0].size());
  EXPECT_TRUE(h.recorder.issues.empty());
  EXPECT_EQ(0, h.page.restores);
}

TEST(PageTranslatorTest, ANewDocumentForgetsTheTranslationWithoutTouchingIt) {
  Harness h;
  h.page.nodes = {{1, "Hello"}};
  h.translator.Translate("de");
  ASSERT_EQ(State::kTranslated, h.translator.state());

  h.translator.Reset();
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_EQ(0, h.page.restores);
  EXPECT_EQ((std::vector<State>{State::kWorking, State::kTranslated,
                                State::kIdle}),
            h.recorder.states);
}

TEST(PageTranslatorTest, ANewDocumentDropsTheWorkOnThePreviousOne) {
  Harness h;
  h.page.nodes = {{1, "Hello"}};
  h.page.hold = true;
  h.translator.Translate("de");
  ASSERT_EQ(State::kWorking, h.translator.state());

  h.translator.Reset();
  EXPECT_EQ(State::kIdle, h.translator.state());

  // The previous document answers after all.
  PageText late;
  late.nodes = {{1, "Hello"}};
  std::move(h.page.pending).Run(std::move(late));
  EXPECT_TRUE(h.bridge.samples.empty());
  EXPECT_TRUE(h.page.applied.empty());
  EXPECT_EQ(State::kIdle, h.translator.state());
  EXPECT_EQ(0, h.page.restores);
}

TEST(PageTranslatorTest, TellsItsObserversWhenItGoesAway) {
  FakePage page;
  FakeBridge bridge;
  auto translator = std::make_unique<PageTranslator>(&bridge, &page);
  Recorder recorder(translator.get());
  translator->AddObserver(&recorder);

  translator.reset();
  EXPECT_TRUE(recorder.destroyed);
}

}  // namespace
}  // namespace ahoi::translate
