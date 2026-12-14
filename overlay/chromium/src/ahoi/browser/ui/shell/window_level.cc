// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_level.h"

#include <utility>

#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "ui/base/ui_base_types.h"
#include "ui/views/widget/widget.h"

namespace ahoi::window_level {
namespace {

base::RepeatingCallbackList<void(views::Widget*)>& Observers() {
  static base::NoDestructor<base::RepeatingCallbackList<void(views::Widget*)>>
      observers;
  return *observers;
}

}  // namespace

bool IsAlwaysOnTop(const views::Widget* widget) {
  return widget && widget->is_top_level() &&
         widget->GetZOrderLevel() == ui::ZOrderLevel::kFloatingWindow;
}

bool IsAlwaysOnTop(gfx::NativeWindow window) {
  return IsAlwaysOnTop(views::Widget::GetWidgetForNativeWindow(window));
}

void SetAlwaysOnTop(views::Widget* widget, bool always_on_top) {
  if (!widget || !widget->is_top_level() ||
      IsAlwaysOnTop(widget) == always_on_top) {
    return;
  }
  widget->SetZOrderLevel(always_on_top ? ui::ZOrderLevel::kFloatingWindow
                                       : ui::ZOrderLevel::kNormal);
  Observers().Notify(widget);
}

bool ToggleAlwaysOnTop(gfx::NativeWindow window) {
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(window);
  if (!widget) {
    return false;
  }
  SetAlwaysOnTop(widget, !IsAlwaysOnTop(widget));
  return IsAlwaysOnTop(widget);
}

base::CallbackListSubscription AddObserver(
    base::RepeatingCallback<void(views::Widget*)> callback) {
  return Observers().Add(std::move(callback));
}

}  // namespace ahoi::window_level
