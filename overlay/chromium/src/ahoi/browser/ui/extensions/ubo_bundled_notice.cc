// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/extensions/ubo_bundled_notice.h"

#include <memory>
#include <utility>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "ahoi/browser/ui/extensions/ubo_ui_tokens.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/constrained_window/constrained_window_views.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom-shared.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"

namespace ahoi::extensions {
namespace {

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

bool IsNoticeWindow(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile() && browser->GetProfile()->IsRegularProfile() &&
         browser->GetWindow() && !browser->IsDeleteScheduled();
}

BrowserWindowInterface* NoticeWindowFor(Profile* profile) {
  BrowserWindowInterface* found = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (IsNoticeWindow(browser) && browser->GetProfile() == profile) {
          found = browser;
          return false;
        }
        return true;
      });
  return found;
}

void ShowNotice(BrowserWindowInterface* browser,
                base::WeakPtr<UboService> service,
                bool lite_installed) {
  auto dialog = std::make_unique<views::DialogDelegate>();
  dialog->SetModalType(ui::mojom::ModalType::kWindow);
  dialog->SetTitle(Text(u"uBlock Origin ist installiert",
                        u"uBlock Origin is installed"));
  dialog->SetButtons(static_cast<int>(ui::mojom::DialogButton::kOk) |
                     static_cast<int>(ui::mojom::DialogButton::kCancel));
  dialog->SetButtonLabel(ui::mojom::DialogButton::kOk,
                         Text(u"Behalten", u"Keep"));
  dialog->SetButtonLabel(ui::mojom::DialogButton::kCancel,
                         Text(u"Entfernen", u"Remove"));
  dialog->SetDefaultButton(static_cast<int>(ui::mojom::DialogButton::kOk));
  dialog->SetCancelCallback(base::BindOnce(
      [](base::WeakPtr<UboService> service) {
        if (service) {
          service->RemoveBundledUbo();
        }
      },
      service));
  dialog->set_fixed_width(ui_tokens::kDialogWidth);
  dialog->set_margins(
      views::LayoutProvider::Get()->GetDialogInsetsForContentType(
          views::DialogContentType::kText, views::DialogContentType::kText));
  auto label =
      std::make_unique<views::Label>(UboBundledNoticeMessage(lite_installed));
  label->SetMultiLine(true);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  dialog->SetContentsView(std::move(label));
  constrained_window::CreateBrowserModalDialogViews(
      std::move(dialog), browser->GetWindow()->GetNativeWindow())
      ->Show();
}

class NoticeTracking final : public BrowserCollectionObserver,
                             public UboService::Observer {
 public:
  NoticeTracking() {
    browsers_.Observe(GlobalBrowserCollection::GetInstance());
    GlobalBrowserCollection::GetInstance()->ForEach(
        [this](BrowserWindowInterface* browser) {
          OnBrowserCreated(browser);
          return true;
        });
  }
  NoticeTracking(const NoticeTracking&) = delete;
  NoticeTracking& operator=(const NoticeTracking&) = delete;
  ~NoticeTracking() override = default;

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    // The window may still be under construction; IsNoticeWindow() is checked
    // again when the notice is about to open.
    if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
        !browser->GetProfile() || !browser->GetProfile()->IsRegularProfile()) {
      return;
    }
    UboService* service =
        UboServiceFactory::GetForProfile(browser->GetProfile());
    if (!service) {
      return;
    }
    if (!services_.IsObservingSource(service)) {
      services_.AddObservation(service);
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&NoticeTracking::MaybeShowLater,
                                  weak_factory_.GetWeakPtr(),
                                  service->GetWeakPtr()));
  }

  // UboService::Observer:
  void OnUboServiceStatusChanged(const UboServiceStatus& status) override {
    // The status does not name its service; check every observed one. There
    // is one per open regular profile. Showing acknowledges the notice, and
    // that publishes again: it must not run inside this notification, which
    // UboService::Publish() delivers from a list that forbids reentrancy.
    for (UboService* service : services_.sources()) {
      if (service->status().bundled_notice_pending) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE,
            base::BindOnce(&NoticeTracking::MaybeShowLater,
                           weak_factory_.GetWeakPtr(), service->GetWeakPtr()));
        return;
      }
    }
  }

  void OnUboServiceShuttingDown(UboService* service) override {
    if (services_.IsObservingSource(service)) {
      services_.RemoveObservation(service);
    }
  }

 private:
  void MaybeShowLater(base::WeakPtr<UboService> service) {
    if (service) {
      MaybeShow(service.get());
    }
  }

  void MaybeShow(UboService* service) {
    if (!service->status().bundled_notice_pending ||
        service->IsBundledInstallPending()) {
      return;
    }
    Profile* profile = service->profile();
    BrowserWindowInterface* browser =
        profile ? NoticeWindowFor(profile) : nullptr;
    if (!browser) {
      return;
    }
    const bool lite_installed = service->status().inventory.lite.installed;
    // Acknowledge before showing: the notice appears exactly once, also when
    // the window closes with it still open.
    service->AcknowledgeBundledNotice();
    ShowNotice(browser, service->GetWeakPtr(), lite_installed);
  }

  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browsers_{this};
  base::ScopedMultiSourceObservation<UboService, UboService::Observer>
      services_{this};
  base::WeakPtrFactory<NoticeTracking> weak_factory_{this};
};

}  // namespace

std::u16string UboBundledNoticeMessage(bool lite_installed) {
  std::u16string message = Text(
      u"Ahoi hat uBlock Origin installiert. Der Werbe- und Trackerblocker ist "
      u"ab jetzt in diesem Profil aktiv, auch in privaten Fenstern.",
      u"Ahoi installed uBlock Origin. The ad and tracker blocker is now "
      u"active in this profile, also in private windows.");
  if (lite_installed) {
    message += Text(
        u" uBlock Origin Lite bleibt zusätzlich installiert; beide laufen "
        u"nebeneinander.",
        u" uBlock Origin Lite stays installed as well; both run side by side.");
  }
  message += Text(
      u" In den Ahoi-Einstellungen kannst du uBlock Origin jederzeit "
      u"wiederherstellen.",
      u" You can restore uBlock Origin in Ahoi settings at any time.");
  return message;
}

void InstallUboBundledNoticeTracking() {
  static NoticeTracking* instance = nullptr;
  if (instance || !IsUboClassicEnabled() ||
      !GlobalBrowserCollection::GetInstance()) {
    return;
  }
  // Lives for the rest of the process; the first browser window installs it.
  instance = new NoticeTracking();
}

}  // namespace ahoi::extensions
