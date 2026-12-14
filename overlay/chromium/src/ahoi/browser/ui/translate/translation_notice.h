// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TRANSLATE_TRANSLATION_NOTICE_H_
#define AHOI_BROWSER_UI_TRANSLATE_TRANSLATION_NOTICE_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"

namespace views {
class BubbleDialogDelegate;
class View;
class Widget;
}  // namespace views

namespace ahoi::translate {

// One sentence in a bubble at the translate button, for a translation that
// did not happen. It closes on a click elsewhere and on Escape. Anchored to a
// toolbar button it keeps the floating navigation surface up while it shows.
class TranslationNotice {
 public:
  TranslationNotice();
  TranslationNotice(const TranslationNotice&) = delete;
  TranslationNotice& operator=(const TranslationNotice&) = delete;
  ~TranslationNotice();

  // Replaces a notice that is still showing. With an `action_label` the
  // notice has one button; it runs `action` and closes the notice.
  void Show(views::View* anchor,
            const std::u16string& message,
            const std::u16string& action_label = std::u16string(),
            base::OnceClosure action = base::OnceClosure());

  void Close();

 private:
  void OnClosed();

  std::unique_ptr<views::BubbleDialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  base::WeakPtrFactory<TranslationNotice> weak_factory_{this};
};

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_UI_TRANSLATE_TRANSLATION_NOTICE_H_
