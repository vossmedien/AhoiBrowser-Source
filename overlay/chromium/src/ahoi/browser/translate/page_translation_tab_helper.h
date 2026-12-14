// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATION_TAB_HELPER_H_
#define AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATION_TAB_HELPER_H_

#include <vector>

#include "ahoi/browser/translate/page_translator.h"
#include "base/process/kill.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace content {
class Page;
class WebContents;
}  // namespace content

namespace ahoi::translate {

// The page translation of one tab. It exists from the first time the user
// asks for a translation in that tab (or the toolbar looks at it), reads and
// writes only the tab's primary main frame, and starts over with every new
// document. Text in embedded frames is not translated.
class PageTranslationTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<PageTranslationTabHelper>,
      private PageTextClient {
 public:
  PageTranslationTabHelper(const PageTranslationTabHelper&) = delete;
  PageTranslationTabHelper& operator=(const PageTranslationTabHelper&) =
      delete;
  ~PageTranslationTabHelper() override;

  // True for the pages a translation is offered on: documents loaded over
  // http, https or from a file. Browser pages and extensions are not.
  static bool CanTranslate(content::WebContents* contents);

  PageTranslator& translator() { return translator_; }

 private:
  friend class content::WebContentsUserData<PageTranslationTabHelper>;
  explicit PageTranslationTabHelper(content::WebContents* contents);

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override;
  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override;

  // PageTextClient:
  void ExtractText(ExtractCallback callback) override;
  void ApplyTranslation(const std::vector<PageTextNode>& updates) override;
  void RestoreText() override;

  PageTranslator translator_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_PAGE_TRANSLATION_TAB_HELPER_H_
