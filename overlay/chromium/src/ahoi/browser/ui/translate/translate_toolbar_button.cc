// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/translate/translate_toolbar_button.h"

#include <string>
#include <utility>

#include "ahoi/browser/translate/page_translation_tab_helper.h"
#include "ahoi/browser/translate/page_translator.h"
#include "ahoi/browser/translate/system_translate.h"
#include "ahoi/browser/ui/translate/translate_strings.h"
#include "ahoi/browser/ui/translate/translation_notice.h"
#include "base/functional/bind.h"
#include "base/functional/function_ref.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/raw_ptr.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/widget/widget.h"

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

  // An empty workspace shows no page, while the tab model keeps another
  // workspace's tab active. `visible` tells whether that is the case now;
  // `subscribe` registers the closure that runs when it changes.
  void FollowEmptyState(
      base::RepeatingCallback<bool()> visible,
      base::FunctionRef<base::CallbackListSubscription(base::RepeatingClosure)>
          subscribe);

 private:
  // ToolbarButton:
  void AddedToWidget() override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // PageTranslator::Observer:
  void OnPageTranslationChanged() override;
  void OnPageTranslationIssue(const TranslationIssue& issue) override;
  void OnPageTranslatorDestroyed() override;

  bool IsEmptyStateVisible() const;
  void OnEmptyStateChanged();
  void OnPressed();
  // Follows the page translation of `contents`, the active tab.
  void Follow(content::WebContents* contents);
  void Update();

  // The translation of the active tab; null without a tab.
  raw_ptr<PageTranslationTabHelper> tab_ = nullptr;
  translate::TranslationNotice notice_;
  base::RepeatingCallback<bool()> empty_state_visible_;
  base::CallbackListSubscription empty_state_subscription_;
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

void TranslateToolbarButton::FollowEmptyState(
    base::RepeatingCallback<bool()> visible,
    base::FunctionRef<base::CallbackListSubscription(base::RepeatingClosure)>
        subscribe) {
  empty_state_visible_ = std::move(visible);
  empty_state_subscription_ = subscribe(base::BindRepeating(
      &TranslateToolbarButton::OnEmptyStateChanged, base::Unretained(this)));
  Update();
}

void TranslateToolbarButton::AddedToWidget() {
  ToolbarButton::AddedToWidget();
  // The toolbar is built before the browser knows its window, so only the
  // widget leads to the BrowserView here. Immersive fullscreen moves the
  // toolbar to a widget of its own; the first BrowserView stays the right one.
  if (empty_state_visible_) {
    return;
  }
  if (BrowserView* const browser_view =
          BrowserView::GetBrowserViewForNativeWindow(
              GetWidget()->GetNativeWindow())) {
    // The BrowserView owns this button through its view tree.
    FollowEmptyState(
        base::BindRepeating(&BrowserView::IsAhoiEmptyStateVisible,
                            base::Unretained(browser_view)),
        [browser_view](base::RepeatingClosure changed) {
          return browser_view->RegisterAhoiEmptyStateChanged(
              std::move(changed));
        });
  }
}

void TranslateToolbarButton::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed()) {
    Follow(selection.new_contents);
  } else if (change.type() == TabStripModelChange::kInserted) {
    // BrowserView leaves the empty state for an inserted tab without
    // announcing it.
    Update();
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
  // The page it is about is not on screen.
  if (IsEmptyStateVisible()) {
    return;
  }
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

bool TranslateToolbarButton::IsEmptyStateVisible() const {
  return empty_state_visible_ && empty_state_visible_.Run();
}

void TranslateToolbarButton::OnEmptyStateChanged() {
  notice_.Close();
  Update();
}

void TranslateToolbarButton::OnPressed() {
  if (!tab_ || IsEmptyStateVisible()) {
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
  // An empty workspace keeps the button in place, but says nothing about the
  // hidden tab and does nothing to it.
  const bool page_shown = offered && !IsEmptyStateVisible();
  SetEnabled(page_shown);
  const PageTranslator::State state =
      page_shown ? tab_->translator().state() : PageTranslator::State::kIdle;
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

std::unique_ptr<views::View> CreateTranslateToolbarButtonForTesting(
    BrowserWindowInterface* browser,
    base::RepeatingCallback<bool()> empty_state_visible,
    base::RepeatingClosureList& empty_state_changed) {
  auto button = std::make_unique<TranslateToolbarButton>(browser);
  button->FollowEmptyState(std::move(empty_state_visible),
                           [&empty_state_changed](base::RepeatingClosure run) {
                             return empty_state_changed.Add(std::move(run));
                           });
  return button;
}

}  // namespace ahoi
