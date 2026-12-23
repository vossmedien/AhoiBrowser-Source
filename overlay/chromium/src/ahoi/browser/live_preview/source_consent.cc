// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/source_consent.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/infobars/confirm_infobar_creation_allowlist.h"
#include "chrome/browser/infobars/confirm_infobar_creator.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/confirm_infobar_delegate.h"
#include "components/infobars/core/infobar.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/widget/widget.h"

namespace ahoi::live_preview {
namespace {

constexpr size_t kMaxTitleLength = 80;

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

class QuestionDelegate final : public ui::DialogModelDelegate {
 public:
  explicit QuestionDelegate(base::OnceCallback<void(bool)> answer)
      : answer_(std::move(answer)) {}
  QuestionDelegate(const QuestionDelegate&) = delete;
  QuestionDelegate& operator=(const QuestionDelegate&) = delete;
  ~QuestionDelegate() override { Answer(false); }

  void Answer(bool accepted) {
    if (answer_) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(std::move(answer_), accepted));
    }
  }

 private:
  base::OnceCallback<void(bool)> answer_;
};

class Question final : public Holder {
 public:
  explicit Question(views::Widget* widget)
      : widget_(widget ? widget->GetWeakPtr() : nullptr) {}
  ~Question() override {
    if (widget_ && !widget_->IsClosed()) {
      widget_->Close();
    }
  }

 private:
  base::WeakPtr<views::Widget> widget_;
};

class ShownTabInfoBarDelegate final : public ConfirmInfoBarDelegate {
 public:
  ShownTabInfoBarDelegate(std::u16string device_name, base::OnceClosure on_stop)
      : device_name_(std::move(device_name)), on_stop_(std::move(on_stop)) {}
  // A bar that disappears for any reason ends the preview.
  ~ShownTabInfoBarDelegate() override { Stop(); }

  // ConfirmInfoBarDelegate:
  infobars::InfoBarDelegate::InfoBarIdentifier GetIdentifier() const override {
    return AHOI_LIVE_PREVIEW_INFOBAR_DELEGATE;
  }
  std::u16string GetMessageText() const override {
    return base::StrCat({Text(u"„", u"“"), device_name_,
                         Text(u"“ sieht diesen Tab gerade. Nur Bild.",
                              u"” is viewing this tab. Picture only.")});
  }
  int GetButtons() const override { return BUTTON_OK; }
  std::u16string GetButtonLabel(InfoBarButton button) const override {
    return Text(u"Beenden", u"Stop");
  }
  bool IsCloseable() const override { return false; }
  bool ShouldExpire(const NavigationDetails& details) const override {
    return false;
  }
  bool Accept() override {
    Stop();
    return true;
  }

  base::WeakPtr<ShownTabInfoBarDelegate> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }
  // The preview already ended: remove the bar without reporting back.
  void Remove() {
    on_stop_.Reset();
    if (infobar()) {
      infobar()->RemoveSelf();
    }
  }

 private:
  void Stop() {
    if (on_stop_) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, std::move(on_stop_));
    }
  }

  const std::u16string device_name_;
  base::OnceClosure on_stop_;
  base::WeakPtrFactory<ShownTabInfoBarDelegate> weak_factory_{this};
};

}  // namespace

// Has access to the gate for bars in tabs, see the allowlist.
class SourceNotice final : public Holder {
 public:
  static std::unique_ptr<Holder> Show(content::WebContents* contents,
                                      const std::u16string& device_name,
                                      base::OnceClosure on_stop) {
    infobars::ContentInfoBarManager* const manager =
        contents ? infobars::ContentInfoBarManager::FromWebContents(contents)
                 : nullptr;
    if (!manager) {
      return nullptr;
    }
    auto delegate = std::make_unique<ShownTabInfoBarDelegate>(
        device_name, std::move(on_stop));
    base::WeakPtr<ShownTabInfoBarDelegate> weak = delegate->GetWeakPtr();
    manager->AddInfoBar(CreateConfirmInfoBar(
        ConfirmInfoBarCreationAllowlist::GetPassKeyForMigration(),
        std::move(delegate)));
    // The manager drops the bar when the tab does not show any.
    return weak ? std::make_unique<SourceNotice>(std::move(weak)) : nullptr;
  }

  explicit SourceNotice(base::WeakPtr<ShownTabInfoBarDelegate> delegate)
      : delegate_(std::move(delegate)) {}
  ~SourceNotice() override {
    if (delegate_) {
      delegate_->Remove();
    }
  }

 private:
  base::WeakPtr<ShownTabInfoBarDelegate> delegate_;
};

std::unique_ptr<Holder> AskToShowTab(content::WebContents* contents,
                                     const std::u16string& device_name,
                                     base::OnceCallback<void(bool)> answer) {
  // An unshown question declines when the delegate goes away.
  auto delegate = std::make_unique<QuestionDelegate>(std::move(answer));
  QuestionDelegate* const question = delegate.get();
  tabs::TabInterface* const tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  BrowserWindowInterface* const browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!browser || browser->IsDeleteScheduled() || !browser->GetWindow()) {
    return nullptr;
  }
  std::u16string title;
  gfx::ElideString(contents->GetTitle(), kMaxTitleLength, &title);
  auto dialog =
      ui::DialogModel::Builder(std::move(delegate))
          .SetTitle(Text(u"Diesen Tab zeigen?", u"Show this tab?"))
          .AddParagraph(ui::DialogModelLabel(
              base::StrCat({Text(u"„", u"“"), device_name,
                            Text(u"“ möchte eine Live-Vorschau von „",
                                 u"” wants a live preview of “"),
                            title, Text(u"“.", u"”.")})))
          .AddParagraph(
              ui::DialogModelLabel(
                  Text(u"Nur Bild · kein Ton · keine Steuerung. Du kannst die "
                       u"Vorschau jederzeit beenden.",
                       u"Picture only · no sound · no control. You can stop "
                       u"the preview at any time."))
                  .set_is_secondary())
          .AddOkButton(base::BindOnce(&QuestionDelegate::Answer,
                                      base::Unretained(question), true),
                       ui::DialogModel::Button::Params().SetLabel(
                           Text(u"Zeigen", u"Show")))
          .AddCancelButton(base::BindOnce(&QuestionDelegate::Answer,
                                          base::Unretained(question), false),
                           ui::DialogModel::Button::Params().SetLabel(
                               Text(u"Ablehnen", u"Decline")))
          .SetCloseActionCallback(base::BindOnce(
              &QuestionDelegate::Answer, base::Unretained(question), false))
          .OverrideShowCloseButton(true)
          // The question may appear while the user is typing.
          .OverrideDefaultButton(ui::mojom::DialogButton::kNone)
          .Build();
  views::Widget* const widget = constrained_window::ShowBrowserModal(
      std::move(dialog), browser->GetWindow()->GetNativeWindow());
  // The user usually sits at the other Mac; ask without taking the focus.
  browser->GetWindow()->FlashFrame(true);
  return std::make_unique<Question>(widget);
}

std::unique_ptr<Holder> ShowTabIsShown(content::WebContents* contents,
                                       const std::u16string& device_name,
                                       base::OnceClosure on_stop) {
  return SourceNotice::Show(contents, device_name, std::move(on_stop));
}

}  // namespace ahoi::live_preview
