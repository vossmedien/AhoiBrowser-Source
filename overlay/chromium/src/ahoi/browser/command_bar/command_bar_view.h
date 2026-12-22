// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_VIEW_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_VIEW_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "ahoi/browser/ui/appearance/appearance_runtime_signals.h"
#include "ahoi/browser/ui/appearance/native_panel_material.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

namespace ui {
class DropTargetEvent;
class KeyEvent;
class LayerTreeOwner;
class SimpleMenuModel;
}  // namespace ui

namespace views {
class Label;
class Textfield;
}

class PrefService;

namespace ahoi {

class CommandBarInputFocusRing;
class CommandBarKeyHintsView;
class CommandBarResultRow;

// Content view hosted by a separate BubbleDialogDelegate. Keeping the delegate
// and View separate follows M151's supported ownership model and lets the
// controller own the bubble Widget explicitly.
class CommandBarView : public views::View, public views::TextfieldController {
 public:
  using SuggestionsCallback =
      base::RepeatingCallback<std::vector<CommandBarSuggestion>(
          std::u16string_view)>;
  using ExecuteCallback =
      base::RepeatingCallback<bool(const CommandBarSuggestion&,
                                   std::u16string_view)>;
  // The row the user hovered or selected with the keyboard (and its view),
  // or nullptr once the selection is no longer the user's.
  using PreviewCallback =
      base::RepeatingCallback<void(const CommandBarSuggestion*, views::View*)>;
  // The pointer must travel this far over a freshly built list before hover
  // moves the selection (see OnResultPointer).
  static constexpr int kHoverSlop = 4;

  CommandBarView(CommandBarDisposition disposition,
                 std::u16string placeholder,
                 SuggestionsCallback suggestions_callback,
                 ExecuteCallback execute_callback,
                 base::RepeatingClosure close_callback,
                 base::OnceClosure destroyed_callback,
                 PrefService* prefs = nullptr);
  CommandBarView(const CommandBarView&) = delete;
  CommandBarView& operator=(const CommandBarView&) = delete;
  ~CommandBarView() override;

  void SetInitialQuery(std::u16string query, bool prefer_input_fallback);
  void SetPreviewCallback(PreviewCallback preview_callback);
  void FocusInput();
  void ReapplyAppearance();
  // Re-runs the current local query after an asynchronous source (history or
  // favicon cache) has published fresher data.
  void RefreshSuggestions();
  CommandBarDisposition disposition() const { return disposition_; }
  // Set while a Shift+Return or Option+Return acceptance runs; the address
  // then opens as a Peek or a split instead of in `disposition()`.
  std::optional<CommandBarDisposition> accept_override() const {
    return accept_override_;
  }
  const std::optional<CommandBarSiteSearchProvider>& site_search_provider()
      const {
    return site_search_provider_;
  }

  // Test surface intentionally exposes semantic state rather than child-order
  // implementation details.
  size_t suggestion_count_for_testing() const { return suggestions_.size(); }
  std::optional<size_t> selected_index_for_testing() const {
    return selected_index_;
  }
  views::Textfield* textfield_for_testing() { return textfield_; }
  // The address rest the bar appended to the typed text, empty without one.
  const std::u16string& inline_completion_for_testing() const {
    return inline_completion_;
  }
  views::View* results_view_for_testing() { return results_view_; }
  views::View* row_for_testing(size_t index) const;
  bool row_selected_for_testing(size_t index) const;
  bool HandleKeyEventForTesting(const ui::KeyEvent& event);
  bool HandleResultKeyEventForTesting(size_t index, const ui::KeyEvent& event);
  // Simulates the pointer at `screen_point` over row `index`.
  void HoverResultForTesting(size_t index, const gfx::Point& screen_point);
  // Where the pointer rests when the list is rebuilt (default: the screen's
  // cursor position).
  void SetCursorPointProviderForTesting(
      base::RepeatingCallback<gfx::Point()> provider);
  bool input_focus_ring_showing_for_testing() const;

  // views::View:
  void OnThemeChanged() override;

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;
  void OnBeforePaste(views::Textfield* sender,
                     base::OnceCallback<void(std::optional<std::u16string>)>
                         callback) override;
  views::View::DropCallback CreateDropCallback(
      const ui::DropTargetEvent& event) override;
  void UpdateContextMenu(ui::SimpleMenuModel* menu_contents) override;

  // "Einfügen und öffnen" from the input's context menu: pastes the
  // clipboard text and accepts its default row like Return.
  void PasteAndGo();

 private:
  void OnAppearanceChanged(const appearance::GlassPolicy& policy);

  void RebuildSuggestions(bool prefer_input_fallback);
  void AddGroupHeader(CommandBarSuggestionGroup group,
                      const CommandBarSuggestion& first_row);
  // `by_user`: a hover or keyboard selection, which may show a preview.
  void SelectIndex(std::optional<size_t> index,
                   bool request_focus,
                   bool by_user = false);
  void UpdatePreview();
  bool MoveSelection(int delta, bool request_focus);
  bool AcceptSelection();
  bool EnterSiteSearchMode();
  void LeaveSiteSearchMode();
  void ScheduleAcceptSelection();
  bool HandleResultKeyEvent(size_t index, const ui::KeyEvent& event);
  // Rows rebuilt under a resting pointer receive enter events without any
  // movement. Hover selects only once the pointer is kHoverSlop away from
  // where it rested when the list was rebuilt; focus (nullopt) always
  // selects.
  void OnResultPointer(size_t index, std::optional<gfx::Point> screen_point);
  // Defined in command_bar_view_input.cc. Appends and selects the rest of
  // the most likely local address after a typed character.
  void ApplyInlineCompletion();
  // The text without a shown, still selected inline completion.
  std::u16string TypedText() const;
  // Cmd+Return: the default engine's search for exactly the typed text.
  bool AcceptForcedSearch();
  void OnPasteAndGoText(std::u16string text);
  void PerformDrop(const ui::DropTargetEvent& event,
                   ui::mojom::DragOperation& output_drag_op,
                   std::unique_ptr<ui::LayerTreeOwner> drag_image_layer_owner);
  void CloseCommandBar();

  const CommandBarDisposition disposition_;
  std::optional<CommandBarDisposition> accept_override_;
  SuggestionsCallback suggestions_callback_;
  ExecuteCallback execute_callback_;
  base::RepeatingClosure close_callback_;
  base::OnceClosure destroyed_callback_;

  raw_ptr<views::Textfield> textfield_ = nullptr;
  raw_ptr<views::Label> site_search_label_ = nullptr;
  std::optional<CommandBarSiteSearchProvider> site_search_provider_;
  std::u16string query_before_site_search_;
  // The text as last typed and the completion shown after it.
  std::u16string typed_text_;
  std::u16string inline_completion_;
  std::u16string initial_placeholder_;
  raw_ptr<views::View> results_view_ = nullptr;
  raw_ptr<CommandBarKeyHintsView> key_hints_ = nullptr;
  std::unique_ptr<CommandBarInputFocusRing> input_focus_ring_;
  std::vector<raw_ptr<CommandBarResultRow>> rows_;
  std::vector<CommandBarSuggestion> suggestions_;
  std::optional<size_t> selected_index_;
  bool selection_by_user_ = false;
  bool refreshing_ = false;
  std::optional<gfx::Point> pointer_origin_;
  bool pointer_armed_ = false;
  base::RepeatingCallback<gfx::Point()> cursor_point_provider_;
  PreviewCallback preview_callback_;
  appearance::NativePanelMaterial panel_material_{
      appearance::SurfaceRole::kCommandBar};
  std::unique_ptr<appearance::AppearanceRuntimeSignalSource>
      appearance_signal_source_;
  base::WeakPtrFactory<CommandBarView> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_VIEW_H_
