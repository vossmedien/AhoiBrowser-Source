// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/translate/translate_toolbar_button.h"

#include <string>

#include "ahoi/browser/translate/page_translation_tab_helper.h"
#include "ahoi/browser/translate/page_translator.h"
#include "ahoi/browser/translate/system_translate.h"
#include "ahoi/browser/ui/translate/translate_strings.h"
#include "ahoi/browser/ui/translate/translation_notice.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/raw_ptr.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace ahoi {
namespace {

using translate::PageTranslationTabHelper;
using translate::PageTranslator;
using translate::TranslationIssue;

// The name of a language in the language the notice is written in; empty for
// a language that has none.
std::u16string LanguageName(const std::string& language) {
  return language.empty()
             ? std::u16string()
             : l10n_util::GetDisplayNameForLocale(
                   language, translate::TextLanguage(), /*is_for_ui=*/true);
}

class TranslateToolbarButton final : public ToolbarButton,
                                     public TabStripModelObserver,
                                     public PageTranslator::Observer {
  METADATA_HEADER(TranslateToolbarButton, ToolbarButton)

 public:
  explicit TranslateToolbarButton(BrowserWindowInterface* browser);
  ~TranslateToolbarButton() override;

 private:
  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // PageTranslator::Observer:
  void OnPageTranslationChanged() override;
  void OnPageTranslationIssue(const TranslationIssue& issue) override;
  void OnPageTranslatorDestroyed() override;

  void OnPressed();
  // Follows the page translation of `contents`, the active tab.
  void Follow(content::WebContents* contents);
  void Update();

  // The translation of the active tab; null without a tab.
  raw_ptr<PageTranslationTabHelper> tab_ = nullptr;
  translate::TranslationNotice notice_;
};

TranslateToolbarButton::TranslateToolbarButton(BrowserWindowInterface* browser)
    : ToolbarButton(base::BindRepeating(&TranslateToolbarButton::OnPressed,
                                        base::Unretained(this))) {
  SetVectorIcon(kTranslateOldIcon);
  GetViewAccessibility().SetRole(ax::mojom::Role::kToggleButton);
  TabStripModel* const tabs = browser->GetTabStripModel();
  tabs->AddObserver(this);
  Follow(tabs->GetActiveWebContents());
}

TranslateToolbarButton::~TranslateToolbarButton() {
  if (tab_) {
    tab_->translator().RemoveObserver(this);
  }
  TabStripModelObserver::StopObservingAll(this);
}

void TranslateToolbarButton::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed()) {
    Follow(selection.new_contents);
  }
}

void TranslateToolbarButton::OnPageTranslationChanged() {
  // A new document in the tab arrives here too, and a notice about the
  // previous one has nothing to say any more. A failed translation reports
  // its issue after this call, so its notice stays.
  notice_.Close();
  Update();
}

void TranslateToolbarButton::OnPageTranslationIssue(
    const TranslationIssue& issue) {
  const std::u16string message = translate::IssueMessage(
      issue.kind, LanguageName(issue.source_language),
      LanguageName(issue.target_language));
  if (issue.kind == TranslationIssue::Kind::kLanguagePackMissing) {
    notice_.Show(
        this, message, translate::OpenSettingsLabel(),
        base::BindOnce(&translate::OpenSystemTranslationLanguageSettings));
  } else {
    notice_.Show(this, message);
  }
}

void TranslateToolbarButton::OnPageTranslatorDestroyed() {
  tab_ = nullptr;
  notice_.Close();
  Update();
}

void TranslateToolbarButton::OnPressed() {
  if (!tab_) {
    return;
  }
  notice_.Close();
  PageTranslator& translator = tab_->translator();
  if (translator.state() == PageTranslator::State::kIdle) {
    translator.Translate(
        std::string(base::i18n::GetDefaultIcuLocale().tag_string()));
  } else {
    translator.ShowOriginal();
  }
}

void TranslateToolbarButton::Follow(content::WebContents* contents) {
  if (tab_) {
    tab_->translator().RemoveObserver(this);
    tab_ = nullptr;
  }
  notice_.Close();
  if (contents) {
    PageTranslationTabHelper::CreateForWebContents(contents);
    tab_ = PageTranslationTabHelper::FromWebContents(contents);
    tab_->translator().AddObserver(this);
  }
  Update();
}

void TranslateToolbarButton::Update() {
  const bool offered =
      tab_ && PageTranslationTabHelper::CanTranslate(tab_->web_contents());
  SetVisible(offered);
  const PageTranslator::State state =
      offered ? tab_->translator().state() : PageTranslator::State::kIdle;
  const std::u16string label = translate::ButtonLabel(state);
  SetTooltipText(label);
  GetViewAccessibility().SetName(label);
  SetHighlighted(state != PageTranslator::State::kIdle);
  GetViewAccessibility().SetCheckedState(
      state == PageTranslator::State::kTranslated
          ? ax::mojom::CheckedState::kTrue
          : ax::mojom::CheckedState::kFalse);
}

BEGIN_METADATA(TranslateToolbarButton)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateTranslateToolbarButton(
    BrowserWindowInterface* browser) {
  if (!browser || !browser->GetTabStripModel() ||
      !translate::IsSystemTranslationSupported()) {
    return nullptr;
  }
  return std::make_unique<TranslateToolbarButton>(browser);
}

}  // namespace ahoi
