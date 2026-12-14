// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_WORKSPACE_THEME_EDITOR_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_WORKSPACE_THEME_EDITOR_VIEW_H_

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/ui/appearance/space_theme_draft.h"
#include "base/memory/raw_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/slider.h"
#include "ui/views/view.h"

namespace views {
class Button;
class Label;
}  // namespace views

namespace ahoi::sidebar {

// The "Farben" section of the Workspace dialog (V8, #39): up to three colour
// slots, "+ Farbe", the colour palette for the active slot, a grain slider
// and a light and dark preview of the sidebar gradient. The section owns its
// draft; the dialog reads the result with draft() when it is accepted.
class WorkspaceThemeEditorView final : public views::View,
                                       public views::SliderListener {
  METADATA_HEADER(WorkspaceThemeEditorView, views::View)

 public:
  WorkspaceThemeEditorView(const std::optional<themes::SpaceTheme>& theme,
                           std::optional<uint32_t> accent_argb);
  WorkspaceThemeEditorView(const WorkspaceThemeEditorView&) = delete;
  WorkspaceThemeEditorView& operator=(const WorkspaceThemeEditorView&) =
      delete;
  ~WorkspaceThemeEditorView() override;

  const appearance::SpaceThemeDraft& draft() const { return draft_; }

  // Test hooks for the controls the user presses.
  views::Button* slot_button_for_testing(size_t slot) const;
  views::Button* add_button_for_testing() const { return add_button_; }
  views::Button* palette_button_for_testing(size_t index) const;
  views::Slider* grain_slider_for_testing() const { return grain_slider_; }

 private:
  // views::SliderListener:
  void SliderValueChanged(views::Slider* sender,
                          float value,
                          float old_value,
                          views::SliderChangeReason reason) override;

  void SelectSlot(size_t slot);
  void PickColor(std::optional<uint32_t> color);
  void AddColor();
  // Brings every control and both previews in line with `draft_`. Controls
  // are only shown, hidden or repainted, never removed, so a press handler
  // never destroys its own button.
  void Update();

  appearance::SpaceThemeDraft draft_;
  std::array<raw_ptr<views::Button>, themes::kMaxSpaceThemeStops>
      slot_buttons_{};
  raw_ptr<views::Button> add_button_ = nullptr;
  std::vector<std::pair<raw_ptr<views::Button>, std::optional<uint32_t>>>
      palette_buttons_;
  raw_ptr<views::Label> grain_label_ = nullptr;
  raw_ptr<views::Slider> grain_slider_ = nullptr;
  std::array<raw_ptr<views::View>, 2> previews_{};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_WORKSPACE_THEME_EDITOR_VIEW_H_
