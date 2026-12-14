// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/page_translation_tab_helper.h"

#include <string>
#include <utility>

#include "ahoi/browser/translate/page_text_script.h"
#include "ahoi/browser/translate/system_translate.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace ahoi::translate {

namespace {

// Chromium reserves this world for page translation. Its own translator is
// switched off in Ahoi (privacy defaults), so the world is free, and unlike a
// number of Ahoi's choosing it can never collide with an extension's world.
constexpr int32_t kPageTextWorldId = ISOLATED_WORLD_ID_TRANSLATE;

void RunScript(content::WebContents* contents,
               const std::string& script,
               content::RenderFrameHost::JavaScriptResultCallback callback) {
  content::RenderFrameHost* const frame =
      contents ? contents->GetPrimaryMainFrame() : nullptr;
  if (!frame || !frame->IsRenderFrameLive()) {
    if (callback) {
      std::move(callback).Run(base::Value());
    }
    return;
  }
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::UTF8ToUTF16(script), std::move(callback), kPageTextWorldId);
}

}  // namespace

PageTranslationTabHelper::PageTranslationTabHelper(
    content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<PageTranslationTabHelper>(*contents),
      translator_(GetSystemTranslateBridge(), this) {}

PageTranslationTabHelper::~PageTranslationTabHelper() = default;

// static
bool PageTranslationTabHelper::CanTranslate(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  const GURL& url = contents->GetLastCommittedURL();
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
}

void PageTranslationTabHelper::PrimaryPageChanged(content::Page& page) {
  translator_.Reset();
}

void PageTranslationTabHelper::PrimaryMainFrameRenderProcessGone(
    base::TerminationStatus status) {
  translator_.Reset();
}

void PageTranslationTabHelper::ExtractText(ExtractCallback callback) {
  if (!CanTranslate(web_contents())) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  RunScript(web_contents(), ExtractPageTextScript(),
            base::BindOnce(
                [](ExtractCallback done, base::Value result) {
                  std::move(done).Run(ParsePageText(result));
                },
                std::move(callback)));
}

void PageTranslationTabHelper::ApplyTranslation(
    const std::vector<PageTextNode>& updates) {
  RunScript(web_contents(), ApplyTranslationScript(updates), {});
}

void PageTranslationTabHelper::RestoreText() {
  RunScript(web_contents(), RestorePageTextScript(), {});
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(PageTranslationTabHelper);

}  // namespace ahoi::translate
