// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_RESULT_ROW_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_RESULT_ROW_H_

#include <optional>

#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/command_bar/command_bar_types.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/controls/button/button.h"

namespace ui {
class KeyEvent;
}

namespace ahoi {

// Whether the Tab key without other modifiers was pressed.
bool HasOnlyTabTraversalModifiers(const ui::KeyEvent& event);

// Row height per kind: 44 for a website, 40 for the search for the typed
// text and for tabs, saved pages and history, 38 for an engine query.
int GetCommandBarRowHeight(const CommandBarSuggestion& suggestion);

// One option of the command bar list (design 8 November 2026): icon, title
// with an optional second line, a quiet trailing label, the active-tab
// marker (only on the live active tab) and the ↵ keycap, which is always the
// last child and takes space only while the row is selected.
class CommandBarResultRow final : public views::Button {
  METADATA_HEADER(CommandBarResultRow, views::Button)

 public:
  using KeyCallback = base::RepeatingCallback<bool(const ui::KeyEvent& event)>;
  // The pointer entered or moved over the row (its screen location), or the
  // row took focus (nullopt).
  using PointerCallback =
      base::RepeatingCallback<void(std::optional<gfx::Point> screen_point)>;

  CommandBarResultRow(const CommandBarSuggestion& suggestion,
                      PressedCallback pressed_callback,
                      PointerCallback pointer_callback,
                      KeyCallback key_callback);
  CommandBarResultRow(const CommandBarResultRow&) = delete;
  CommandBarResultRow& operator=(const CommandBarResultRow&) = delete;
  ~CommandBarResultRow() override;

  void SetCommandBarSelected(bool selected);
  bool selected_for_testing() const { return selected_; }
  // The surface colour roles currently painted (nullopt: transparent).
  std::optional<CommandBarColor> surface_fill_for_testing() const {
    return surface_fill_;
  }
  std::optional<CommandBarColor> surface_stroke_for_testing() const {
    return surface_stroke_;
  }
  CommandBarColor title_color_for_testing() const {
    return title_->command_bar_color();
  }

  // views::View:
  bool SkipDefaultKeyEventProcessing(const ui::KeyEvent& event) override;
  bool OnKeyPressed(const ui::KeyEvent& event) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseMoved(const ui::MouseEvent& event) override;
  void OnFocus() override;
  void OnBlur() override;
  void StateChanged(ButtonState old_state) override;

 private:
  void NotifyPointer(const ui::MouseEvent& event);
  void UpdateBackground();
  void UpdateAcceptHint(bool show);

  raw_ptr<CommandBarLabel> title_ = nullptr;
  raw_ptr<CommandBarLabel> accept_hint_ = nullptr;
  // The title's colour while the row is not selected.
  CommandBarColor title_color_ = CommandBarColor::kText;
  std::optional<CommandBarColor> surface_fill_;
  std::optional<CommandBarColor> surface_stroke_;
  PointerCallback pointer_callback_;
  KeyCallback key_callback_;
  const bool is_active_tab_;
  bool selected_ = false;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_RESULT_ROW_H_
