// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATOR_H_
#define AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATOR_H_

#include <stddef.h>

#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/translate/page_text_script.h"
#include "ahoi/browser/translate/translate_bridge.h"
#include "ahoi/browser/translate/translate_segmenter.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"

namespace ahoi::translate {

// The page a PageTranslator works on. The production implementation runs the
// scripts of page_text_script.h in the tab's main frame.
class PageTextClient {
 public:
  using ExtractCallback = base::OnceCallback<void(std::optional<PageText>)>;

  virtual ~PageTextClient() = default;

  // Answers with nothing when the page cannot be read. May never answer when
  // the page goes away; PageTranslator::Reset() covers that.
  virtual void ExtractText(ExtractCallback callback) = 0;
  virtual void ApplyTranslation(const std::vector<PageTextNode>& updates) = 0;
  virtual void RestoreText() = 0;
};

// Why a page was not translated. The page shows its original text again.
struct TranslationIssue {
  enum class Kind {
    // Nothing on the page is text, or its language cannot be told.
    kNoText,
    // The page already is in the target language.
    kSameLanguage,
    // macOS supports the languages but the pack is not on this Mac.
    kLanguagePackMissing,
    kUnsupportedLanguages,
    kFailed,
  };

  Kind kind = Kind::kFailed;
  // Empty while unknown (kNoText, some kFailed).
  std::string source_language;
  std::string target_language;
};

// Translates one page on request and puts the original back on request: read
// the text, ask the translator which language it is and whether the pair is
// installed, translate batch by batch from the top of the page, and write
// each batch back as it arrives. It starts nothing by itself and knows
// neither the browser nor the translator's implementation.
class PageTranslator {
 public:
  enum class State {
    // The page shows its own text.
    kIdle,
    // A translation is running; finished parts are already on the page.
    kWorking,
    kTranslated,
  };

  class Observer : public base::CheckedObserver {
   public:
    // The state changed, or the page under the translator did.
    virtual void OnPageTranslationChanged() {}
    // A translation the user asked for ended without a translated page.
    virtual void OnPageTranslationIssue(const TranslationIssue& issue) {}
    // Last call; the observer must not touch the translator afterwards.
    virtual void OnPageTranslatorDestroyed() {}
  };

  // `bridge` and `client` outlive the translator.
  PageTranslator(TranslateBridge* bridge, PageTextClient* client);
  PageTranslator(const PageTranslator&) = delete;
  PageTranslator& operator=(const PageTranslator&) = delete;
  ~PageTranslator();

  State state() const { return state_; }

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // Translates the page into `target_language`. Ignored unless idle.
  void Translate(const std::string& target_language);

  // Cancels a running translation or leaves a finished one; either way the
  // page gets its original text back.
  void ShowOriginal();

  // The page was replaced by another document: forget everything without
  // touching the page.
  void Reset();

 private:
  void OnTextExtracted(std::optional<PageText> text);
  void OnPrepared(PreparedTranslation prepared);
  void TranslateBatch(size_t batch);
  void OnBatchTranslated(size_t batch, TranslatedTexts translated);
  void Fail(TranslationIssue::Kind kind);
  // Drops the running work, including answers still on their way.
  void Abandon();
  void SetState(State state);
  void NotifyChanged();

  const raw_ptr<TranslateBridge> bridge_;
  const raw_ptr<PageTextClient> client_;
  State state_ = State::kIdle;
  std::string source_language_;
  std::string target_language_;
  std::optional<TranslationPlan> plan_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<PageTranslator> weak_factory_{this};
};

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATOR_H_
