// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff_notice.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/media_handoff/media_handoff.h"
#include "ahoi/browser/media_handoff/media_handoff_prefs.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "chrome/browser/infobars/confirm_infobar_creation_allowlist.h"
#include "chrome/browser/infobars/confirm_infobar_creator.h"
#include "chrome/browser/profiles/profile.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/confirm_infobar_delegate.h"
#include "components/infobars/core/infobar.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "net/http/http_response_headers.h"
#include "url/gurl.h"

namespace ahoi::media_handoff {
namespace {

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

PrefService* PrefsFor(content::WebContents* contents) {
  Profile* profile =
      contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
               : nullptr;
  PrefService* prefs = profile ? profile->GetPrefs() : nullptr;
  return prefs && prefs->FindPreference(kSafariSitesPref) &&
                 prefs->FindPreference(kNoNoticeSitesPref)
             ? prefs
             : nullptr;
}

// The tab's infobar manager when a notice may be shown for its committed page;
// a site on the "Nicht mehr fragen" list gets none.
infobars::ContentInfoBarManager* NoticeManager(content::WebContents* contents) {
  const std::string site = SiteForURL(contents->GetLastCommittedURL());
  PrefService* prefs = PrefsFor(contents);
  if (site.empty() || !prefs || HasSite(*prefs, kNoNoticeSitesPref, site)) {
    return nullptr;
  }
  return infobars::ContentInfoBarManager::FromWebContents(contents);
}

// The navigation reached the Apple Store checkout or was redirected through
// it (#90): a checkout path, or HTTP 541 on the checkout host. The rejected
// guest sign-in is a fetch, so its 541 is seen only by the page; the page then
// ends on the store's 404 page through checkout/go/404.
bool IsAppleCheckoutNavigation(content::NavigationHandle& handle) {
  const net::HttpResponseHeaders* headers = handle.GetResponseHeaders();
  const int status = headers ? headers->response_code() : 0;
  // An error page counts only for the checkout's own 541, never for a
  // network or certificate error on the way.
  if (handle.IsErrorPage()) {
    return status == kAppleStoreRejectedStatus &&
           IsAppleStoreCheckout(handle.GetURL(), status);
  }
  return IsAppleStoreCheckout(handle.GetURL(), status) ||
         std::ranges::any_of(handle.GetRedirectChain(), [](const GURL& url) {
           return IsAppleStoreCheckout(url, 0);
         });
}

// OK: "In Safari öffnen". Cancel: "Immer für diese Website". Link: "Nicht mehr
// fragen". A private window offers only the one-time handoff, which warns
// before the private session is left; it never stores a rule.
class MediaHandoffInfoBarDelegate final : public ConfirmInfoBarDelegate {
 public:
  explicit MediaHandoffInfoBarDelegate(bool off_the_record)
      : off_the_record_(off_the_record) {}

  // ConfirmInfoBarDelegate:
  infobars::InfoBarDelegate::InfoBarIdentifier GetIdentifier() const override {
    return AHOI_MEDIA_HANDOFF_INFOBAR_DELEGATE;
  }
  std::u16string GetMessageText() const override {
    return Text(
        u"Diese Seite braucht geschütztes Video (DRM). In Safari öffnen?",
        u"This page needs protected video (DRM). Open in Safari?");
  }
  int GetButtons() const override {
    return off_the_record_ ? BUTTON_OK : BUTTON_OK | BUTTON_CANCEL;
  }
  std::u16string GetButtonLabel(InfoBarButton button) const override {
    return button == BUTTON_OK
               ? Text(u"In Safari öffnen", u"Open in Safari")
               : Text(u"Immer für diese Website", u"Always for this site");
  }
  std::u16string GetLinkText() const override {
    return off_the_record_ ? std::u16string()
                           : Text(u"Nicht mehr fragen", u"Don't ask again");
  }
  bool Accept() override {
    HandOff();
    return true;
  }
  bool Cancel() override {
    content::WebContents* contents = Contents();
    PrefService* prefs = PrefsFor(contents);
    if (prefs && !off_the_record_) {
      AddSite(*prefs, kSafariSitesPref,
              SiteForURL(contents->GetLastCommittedURL()));
    }
    HandOff();
    return true;
  }
  bool LinkClicked(WindowOpenDisposition disposition) override {
    content::WebContents* contents = Contents();
    PrefService* prefs = PrefsFor(contents);
    if (prefs && !off_the_record_) {
      AddSite(*prefs, kNoNoticeSitesPref,
              SiteForURL(contents->GetLastCommittedURL()));
    }
    return true;
  }

 private:
  content::WebContents* Contents() {
    return infobar() ? infobars::ContentInfoBarManager::WebContentsFromInfoBar(
                           infobar())
                     : nullptr;
  }

  void HandOff() {
    content::WebContents* contents = Contents();
    if (!contents) {
      return;
    }
    // The Ahoi tab stays open; only the sanitized address is handed over.
    HandOffToSafari(contents->GetTopLevelNativeWindow(),
                    contents->GetLastCommittedURL(), off_the_record_);
  }

  const bool off_the_record_;
};

// The Apple Store checkout rejects Ahoi without Widevine (HTTP 541, #71).
// The one button continues in Safari, in the bag of the same store region;
// the text says why the bag does not come along. No rule is offered, so a
// checkout never opens Safari by itself and cannot bounce between browsers.
class AppleCheckoutInfoBarDelegate final : public ConfirmInfoBarDelegate {
 public:
  AppleCheckoutInfoBarDelegate(GURL bag, bool off_the_record)
      : bag_(std::move(bag)), off_the_record_(off_the_record) {}

  // ConfirmInfoBarDelegate:
  infobars::InfoBarDelegate::InfoBarIdentifier GetIdentifier() const override {
    return AHOI_MEDIA_HANDOFF_INFOBAR_DELEGATE;
  }
  std::u16string GetMessageText() const override {
    return Text(
        u"Die Apple-Store-Kasse funktioniert in Ahoi nicht. In Safari "
        u"fortsetzen? Ahoi gibt keine Cookies weiter, der Warenkorb kommt "
        u"deshalb nicht mit: Melde dich in Safari mit deiner Apple-ID an oder "
        u"lege ihn dort neu an.",
        u"Apple Store checkout doesn't work in Ahoi. Continue in Safari? Ahoi "
        u"shares no cookies, so your bag doesn't come along: sign in with "
        u"your Apple ID in Safari or fill the bag there again.");
  }
  int GetButtons() const override { return BUTTON_OK; }
  std::u16string GetButtonLabel(InfoBarButton button) const override {
    return Text(u"In Safari fortsetzen", u"Continue in Safari");
  }
  bool Accept() override {
    content::WebContents* contents =
        infobar() ? infobars::ContentInfoBarManager::WebContentsFromInfoBar(
                        infobar())
                  : nullptr;
    if (contents) {
      // The Ahoi tab stays open; Safari gets only the bag address.
      HandOffToSafari(contents->GetTopLevelNativeWindow(), bag_,
                      off_the_record_);
    }
    return true;
  }

 private:
  const GURL bag_;
  const bool off_the_record_;
};

}  // namespace

MediaHandoffNotice::MediaHandoffNotice(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<MediaHandoffNotice>(*contents) {}

MediaHandoffNotice::~MediaHandoffNotice() = default;

void MediaHandoffNotice::OnUnsupportedPlayback() {
  MaybeShow();
}

void MediaHandoffNotice::DidFinishNavigation(
    content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
      handle->IsSameDocument()) {
    return;
  }
  // Checked before the error page test: a 541 without a body commits as one.
  if (IsAppleCheckoutNavigation(*handle)) {
    if (infobars::ContentInfoBarManager* manager =
            NoticeManager(web_contents())) {
      manager->AddInfoBar(CreateConfirmInfoBar(
          ConfirmInfoBarCreationAllowlist::GetPassKeyForMigration(),
          std::make_unique<AppleCheckoutInfoBarDelegate>(
              AppleStoreBagURL(handle->GetURL()),
              web_contents()->GetBrowserContext()->IsOffTheRecord())));
    }
    return;
  }
  if (handle->IsErrorPage()) {
    return;
  }
  const GURL& url = handle->GetURL();
  PrefService* prefs = PrefsFor(web_contents());
  // A regular window opens Safari for a rule before the page loads
  // (SafariRuleNavigationThrottle). A private window shows the notice instead,
  // so leaving the private session is always confirmed.
  const bool private_rule =
      prefs && web_contents()->GetBrowserContext()->IsOffTheRecord() &&
      HasSite(*prefs, kSafariSitesPref, SiteForURL(url));
  if (IsKnownDrmService(url) || private_rule) {
    MaybeShow();
  }
}

void MediaHandoffNotice::MaybeShow() {
  infobars::ContentInfoBarManager* manager = NoticeManager(web_contents());
  if (!manager) {
    return;
  }
  // An equal notice already in this tab is kept (EqualsDelegate).
  manager->AddInfoBar(CreateConfirmInfoBar(
      ConfirmInfoBarCreationAllowlist::GetPassKeyForMigration(),
      std::make_unique<MediaHandoffInfoBarDelegate>(
          web_contents()->GetBrowserContext()->IsOffTheRecord())));
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(MediaHandoffNotice);

}  // namespace ahoi::media_handoff
