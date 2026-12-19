// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_mouse_button.h"

#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"

namespace ahoi {

HistoryMouseButtonDirection ResolveHistoryMouseButton(
    const ui::MouseEvent& event) {
  const int changed = event.changed_button_flags();
  const int buttons = changed != 0 ? changed : event.button_flags();
  const bool back = (buttons & ui::EF_BACK_MOUSE_BUTTON) != 0;
  const bool forward = (buttons & ui::EF_FORWARD_MOUSE_BUTTON) != 0;
  if (back == forward) {
    return HistoryMouseButtonDirection::kNone;
  }
  return back ? HistoryMouseButtonDirection::kBack
              : HistoryMouseButtonDirection::kForward;
}

bool IsHistoryMouseButtonPress(const ui::MouseEvent& event) {
  return event.type() == ui::EventType::kMousePressed &&
         ResolveHistoryMouseButton(event) !=
             HistoryMouseButtonDirection::kNone;
}

HistoryMouseButtonDirection ResolveHistoryMouseButtonRelease(
    const ui::MouseEvent& event) {
  if (event.type() != ui::EventType::kMouseReleased) {
    return HistoryMouseButtonDirection::kNone;
  }
  return ResolveHistoryMouseButton(event);
}

}  // namespace ahoi
