// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/translate/translation_notice.h"

#include <utility>

#include "ahoi/browser/ui/translate/translate_strings.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::translate {

TranslationNotice::TranslationNotice() = default;

TranslationNotice::~TranslationNotice() {
  Close();
}

void TranslationNotice::Show(views::View* anchor,
                             const std::u16string& message,
                             const std::u16string& action_label,
                             base::OnceClosure action) {
  Close();
  if (!anchor || !anchor->GetWidget()) {
    return;
  }

  auto label = std::make_unique<views::Label>(message);
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  label->SetEnabledColor(visual_style::kText);

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_RIGHT,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  if (action_label.empty() || !action) {
    delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  } else {
    delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kOk));
    delegate->SetButtonLabel(ui::mojom::DialogButton::kOk, action_label);
    delegate->SetAcceptCallback(std::move(action));
  }
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(NoticeTitle());
  delegate->set_fixed_width(visual_style::kDeveloperToolkitWidth);
  delegate->set_margins(gfx::Insets::VH(visual_style::kDeveloperToolkitInset,
                                        visual_style::kDeveloperToolkitInset));
  delegate->set_use_round_corners(true);
  delegate->set_corner_radius(visual_style::kPanelCornerRadius);
  delegate->SetBackgroundColor(visual_style::kChromeSurface);
  delegate->set_close_on_deactivate(true);
  delegate->SetContentsView(std::move(label));

  std::unique_ptr<views::Widget> widget =
      views::BubbleDialogDelegate::CreateBubble(
          delegate.get(),
          base::IgnoreArgs<views::Widget::ClosedReason>(base::BindOnce(
              &TranslationNotice::OnClosed, weak_factory_.GetWeakPtr())));
  if (!widget) {
    return;
  }
  delegate_ = std::move(delegate);
  widget_ = std::move(widget);
  widget_->Show();
}

void TranslationNotice::Close() {
  // No close notification for a notice that is taken down from here.
  weak_factory_.InvalidateWeakPtrs();
  widget_.reset();
  delegate_.reset();
}

void TranslationNotice::OnClosed() {
  // The widget reports its closing from inside its own call stack; it and its
  // delegate are let go once that has unwound.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce([](std::unique_ptr<views::Widget> widget,
                        std::unique_ptr<views::BubbleDialogDelegate>
                            delegate) {
                       widget.reset();
                       delegate.reset();
                     },
                     std::move(widget_), std::move(delegate_)));
}

}  // namespace ahoi::translate
