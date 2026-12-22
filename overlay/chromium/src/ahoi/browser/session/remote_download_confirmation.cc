// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/remote_download_confirmation.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/constrained_window/constrained_window_views.h"
#include "ui/base/base_window.h"
#include "ui/base/models/dialog_model.h"
#include "ui/views/widget/widget.h"

namespace ahoi::session {
namespace {

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

class RemoteDownloadConfirmationDelegate final : public ui::DialogModelDelegate {
 public:
  explicit RemoteDownloadConfirmationDelegate(
      base::OnceCallback<void(bool)> completion)
      : completion_(std::move(completion)) {}

  RemoteDownloadConfirmationDelegate(const RemoteDownloadConfirmationDelegate&) =
      delete;
  RemoteDownloadConfirmationDelegate& operator=(
      const RemoteDownloadConfirmationDelegate&) = delete;

  ~RemoteDownloadConfirmationDelegate() override { Complete(false); }

  void Accept() { Complete(true); }
  void Reject() { Complete(false); }

 private:
  void Complete(bool accepted) {
    if (!completion_) {
      return;
    }
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(completion_), accepted));
  }

  base::OnceCallback<void(bool)> completion_;
};

}  // namespace

void ShowRemoteDownloadConfirmation(
    BrowserWindowInterface* browser,
    const GURL& url,
    base::OnceCallback<void(bool)> completion) {
  if (!browser || browser->IsDeleteScheduled() || !browser->GetWindow()) {
    std::move(completion).Run(false);
    return;
  }
  auto delegate = std::make_unique<RemoteDownloadConfirmationDelegate>(
      std::move(completion));
  auto* delegate_ptr = delegate.get();
  auto dialog = ui::DialogModel::Builder(std::move(delegate))
                    .SetTitle(Text(u"Download-Anfrage", u"Download request"))
                    .AddParagraph(ui::DialogModelLabel(base::StrCat(
                        {Text(u"Download auf diesem Mac starten?\n",
                              u"Start download on this Mac?\n"),
                         base::UTF8ToUTF16(url.spec())})))
                    .AddOkButton(
                        base::BindOnce(
                            &RemoteDownloadConfirmationDelegate::Accept,
                            base::Unretained(delegate_ptr)),
                        ui::DialogModel::Button::Params().SetLabel(
                            Text(u"Laden", u"Download")))
                    .AddCancelButton(
                        base::BindOnce(
                            &RemoteDownloadConfirmationDelegate::Reject,
                            base::Unretained(delegate_ptr)),
                        ui::DialogModel::Button::Params().SetLabel(
                            Text(u"Ablehnen", u"Reject")))
                    .SetCloseActionCallback(base::BindOnce(
                        &RemoteDownloadConfirmationDelegate::Reject,
                        base::Unretained(delegate_ptr)))
                    .OverrideShowCloseButton(true)
                    .Build();
  // Destruction of the delegate rejects an unshown dialog exactly once.
  static_cast<void>(constrained_window::ShowBrowserModal(
      std::move(dialog), browser->GetWindow()->GetNativeWindow()));
}

}  // namespace ahoi::session
