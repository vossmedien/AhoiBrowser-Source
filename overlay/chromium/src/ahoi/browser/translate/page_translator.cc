// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/page_translator.h"

#include <utility>

#include "ahoi/browser/translate/translate_language.h"
#include "base/check.h"
#include "base/functional/bind.h"

namespace ahoi::translate {

namespace {

// Enough running text for a confident language guess.
constexpr size_t kLanguageSampleBytes = 2000;

}  // namespace

PageTranslator::PageTranslator(TranslateBridge* bridge, PageTextClient* client)
    : bridge_(bridge), client_(client) {
  CHECK(bridge_);
  CHECK(client_);
}

PageTranslator::~PageTranslator() {
  for (Observer& observer : observers_) {
    observer.OnPageTranslatorDestroyed();
  }
}

void PageTranslator::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void PageTranslator::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void PageTranslator::Translate(const std::string& target_language) {
  if (state_ != State::kIdle) {
    return;
  }
  target_language_ = TranslationLanguage(target_language);
  source_language_.clear();
  SetState(State::kWorking);
  if (target_language_.empty()) {
    Fail(TranslationIssue::Kind::kFailed);
    return;
  }
  client_->ExtractText(base::BindOnce(&PageTranslator::OnTextExtracted,
                                      weak_factory_.GetWeakPtr()));
}

void PageTranslator::ShowOriginal() {
  if (state_ == State::kIdle) {
    return;
  }
  Abandon();
  client_->RestoreText();
  SetState(State::kIdle);
}

void PageTranslator::Reset() {
  Abandon();
  state_ = State::kIdle;
  NotifyChanged();
}

void PageTranslator::OnTextExtracted(std::optional<PageText> text) {
  if (!text) {
    Fail(TranslationIssue::Kind::kFailed);
    return;
  }
  plan_ = TranslationPlan::Build(text->nodes);
  if (plan_->segment_count() == 0) {
    Fail(TranslationIssue::Kind::kNoText);
    return;
  }
  bridge_->Prepare(plan_->LanguageSample(kLanguageSampleBytes),
                   TranslationLanguage(text->language_hint), target_language_,
                   base::BindOnce(&PageTranslator::OnPrepared,
                                  weak_factory_.GetWeakPtr()));
}

void PageTranslator::OnPrepared(PreparedTranslation prepared) {
  if (prepared.error == TranslateError::kLanguageUnknown) {
    Fail(TranslationIssue::Kind::kNoText);
    return;
  }
  if (prepared.error != TranslateError::kNone) {
    Fail(TranslationIssue::Kind::kFailed);
    return;
  }
  source_language_ = prepared.source_language;
  // First: macOS calls a language paired with itself "unsupported".
  if (SameLanguage(source_language_, target_language_)) {
    Fail(TranslationIssue::Kind::kSameLanguage);
    return;
  }
  switch (prepared.status) {
    case LanguagePairStatus::kInstalled:
      TranslateBatch(0);
      return;
    case LanguagePairStatus::kDownloadable:
      Fail(TranslationIssue::Kind::kLanguagePackMissing);
      return;
    case LanguagePairStatus::kUnsupported:
      Fail(TranslationIssue::Kind::kUnsupportedLanguages);
      return;
  }
}

void PageTranslator::TranslateBatch(size_t batch) {
  if (batch >= plan_->batch_count()) {
    plan_.reset();
    SetState(State::kTranslated);
    return;
  }
  bridge_->Translate(source_language_, target_language_,
                     plan_->BatchTexts(batch),
                     base::BindOnce(&PageTranslator::OnBatchTranslated,
                                    weak_factory_.GetWeakPtr(), batch));
}

void PageTranslator::OnBatchTranslated(size_t batch,
                                       TranslatedTexts translated) {
  switch (translated.error) {
    case TranslateError::kNone:
      break;
    case TranslateError::kNothingToTranslate:
      // The batch keeps its wording; the rest of the page goes on.
      translated.texts.clear();
      break;
    case TranslateError::kLanguagePackMissing:
      Fail(TranslationIssue::Kind::kLanguagePackMissing);
      return;
    case TranslateError::kUnsupportedLanguages:
      Fail(TranslationIssue::Kind::kUnsupportedLanguages);
      return;
    case TranslateError::kLanguageUnknown:
    case TranslateError::kFailed:
      Fail(TranslationIssue::Kind::kFailed);
      return;
  }
  const std::vector<PageTextNode> finished =
      plan_->Complete(batch, translated.texts);
  if (!finished.empty()) {
    client_->ApplyTranslation(finished);
  }
  TranslateBatch(batch + 1);
}

void PageTranslator::Fail(TranslationIssue::Kind kind) {
  Abandon();
  // Also undoes the batches that were already written.
  client_->RestoreText();
  TranslationIssue issue;
  issue.kind = kind;
  issue.source_language = source_language_;
  issue.target_language = target_language_;
  SetState(State::kIdle);
  for (Observer& observer : observers_) {
    observer.OnPageTranslationIssue(issue);
  }
}

void PageTranslator::Abandon() {
  weak_factory_.InvalidateWeakPtrs();
  plan_.reset();
}

void PageTranslator::SetState(State state) {
  if (state_ == state) {
    return;
  }
  state_ = state;
  NotifyChanged();
}

void PageTranslator::NotifyChanged() {
  for (Observer& observer : observers_) {
    observer.OnPageTranslationChanged();
  }
}

}  // namespace ahoi::translate
