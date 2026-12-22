// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_view.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_result_row.h"
#include "ahoi/browser/command_bar/command_bar_search_rows.h"
#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"
#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/trace_event/trace_event.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/grit/generated_resources.h"
#include "components/omnibox/browser/omnibox_text_util.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/dragdrop/os_exchange_data_provider.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/touch_selection/touch_editing_controller.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/client_view.h"

namespace ahoi {

namespace {

bool HasSameSuggestionIdentity(const CommandBarSuggestion& left,
                               const CommandBarSuggestion& right) {
  if (left.kind != right.kind) {
    return false;
  }
  if (left.site_search_provider || right.site_search_provider) {
    return left.site_search_provider == right.site_search_provider &&
           left.title == right.title;
  }
  if (left.item.has_value() && right.item.has_value() &&
      !left.item->stable_id.empty() && !right.item->stable_id.empty()) {
    return left.item->type == right.item->type &&
           left.item->stable_id == right.item->stable_id;
  }
  if (left.destination_url.has_value() && right.destination_url.has_value()) {
    return left.destination_url == right.destination_url;
  }
  return left.title == right.title &&
         left.secondary_text == right.secondary_text;
}

}  // namespace

class CommandBarTextfield final : public views::Textfield {
  METADATA_HEADER(CommandBarTextfield, views::Textfield)

 public:
  explicit CommandBarTextfield(base::RepeatingClosure paste_and_go)
      : paste_and_go_(std::move(paste_and_go)) {}

  bool SkipDefaultKeyEventProcessing(const ui::KeyEvent& event) override;

  // ui::SimpleMenuModel::Delegate, for "Einfügen und öffnen" (IDC_PASTE_AND_GO)
  // that CommandBarView::UpdateContextMenu() adds after "Einfügen".
  using views::Textfield::IsCommandIdEnabled;
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  base::RepeatingClosure paste_and_go_;
};

bool CommandBarTextfield::SkipDefaultKeyEventProcessing(
    const ui::KeyEvent& event) {
  // Deliver palette Tab handling before FocusManager moves to a result row.
  return HasOnlyTabTraversalModifiers(event) ||
         views::Textfield::SkipDefaultKeyEventProcessing(event);
}

bool CommandBarTextfield::IsCommandIdEnabled(int command_id) const {
  if (command_id == IDC_PASTE_AND_GO) {
    // Exactly when "Einfügen" is: an editable field and clipboard text.
    return views::Textfield::IsCommandIdEnabled(
        std::to_underlying(ui::TouchEditable::MenuCommands::kPaste));
  }
  return views::Textfield::IsCommandIdEnabled(command_id);
}

void CommandBarTextfield::ExecuteCommand(int command_id, int event_flags) {
  if (command_id == IDC_PASTE_AND_GO) {
    paste_and_go_.Run();
    return;
  }
  views::Textfield::ExecuteCommand(command_id, event_flags);
}

BEGIN_METADATA(CommandBarTextfield)
END_METADATA

CommandBarView::CommandBarView(CommandBarDisposition disposition,
                               std::u16string placeholder,
                               SuggestionsCallback suggestions_callback,
                               ExecuteCallback execute_callback,
                               base::RepeatingClosure close_callback,
                               base::OnceClosure destroyed_callback,
                               PrefService* prefs)
    : disposition_(disposition),
      suggestions_callback_(std::move(suggestions_callback)),
      execute_callback_(std::move(execute_callback)),
      close_callback_(std::move(close_callback)),
      destroyed_callback_(std::move(destroyed_callback)) {
  CHECK(suggestions_callback_);
  CHECK(execute_callback_);

  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kCommandBarVerticalSpacing));
  SetBackground(nullptr);
  GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);

  auto input_shell = std::make_unique<views::View>();
  input_shell->SetPreferredSize(
      gfx::Size(visual_style::kCommandBarContentWidth,
                visual_style::kCommandBarInputHeight));
  input_shell->SetBackground(CreateCommandBarSurface(
      CommandBarColor::kInputFill, visual_style::kCommandBarInputCornerRadius,
      CommandBarColor::kDivider));
  auto* input_layout =
      input_shell->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal,
          gfx::Insets::VH(0, visual_style::kCommandBarInputHorizontalInset),
          visual_style::kCommandBarInputSpacing));
  input_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto* search_icon = input_shell->AddChildView(
      std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
          vector_icons::kSearchIcon, visual_style::kMutedText,
          visual_style::kCommandBarInputIconSize)));
  search_icon->SetPreferredSize(
      gfx::Size(visual_style::kCommandBarInputIconSize,
                visual_style::kCommandBarInputIconSize));
  search_icon->SetImageSize(gfx::Size(visual_style::kCommandBarInputIconSize,
                                      visual_style::kCommandBarInputIconSize));
  search_icon->GetViewAccessibility().SetIsIgnored(true);

  site_search_label_ =
      input_shell->AddChildView(std::make_unique<views::Label>());
  site_search_label_->SetEnabledColor(visual_style::kMutedText);
  site_search_label_->SetMaximumWidthSingleLine(
      visual_style::kCommandBarContentWidth / 2);
  site_search_label_->SetVisible(false);
  initial_placeholder_ = placeholder;

  textfield_ = input_shell->AddChildView(
      std::make_unique<CommandBarTextfield>(base::BindRepeating(
          &CommandBarView::PasteAndGo, base::Unretained(this))));
  textfield_->SetController(this);
  textfield_->SetPlaceholderText(placeholder);
  textfield_->SetAccessibleName(placeholder);
  textfield_->SetBorder(nullptr);
  textfield_->SetFontList(CommandBarFont(visual_style::kCommandBarInputFontSize,
                                         gfx::Font::Weight::MEDIUM));
  // Replaced by the resolved input fill in OnThemeChanged().
  textfield_->SetBackgroundColor(visual_style::kRaisedSurface);
  textfield_->SetTextColorId(visual_style::kText);
  textfield_->SetPlaceholderTextColorId(visual_style::kMutedText);
  textfield_->RemoveHoverEffect();
  input_layout->SetFlexForView(textfield_, 1);
  input_focus_ring_ =
      std::make_unique<CommandBarInputFocusRing>(input_shell.get(), textfield_);
  AddChildView(std::move(input_shell));

  auto results_view = std::make_unique<views::View>();
  results_view->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kCommandBarResultSpacing));
  results_view->GetViewAccessibility().SetRole(ax::mojom::Role::kListBox);
  results_view_ = AddChildView(std::move(results_view));
  layout->SetFlexForView(results_view_, 1);
  key_hints_ = AddChildView(CreateCommandBarKeyHints());

  const ui::AXPlatformNodeId textfield_id =
      textfield_->GetViewAccessibility().GetUniqueId();
  const ui::AXPlatformNodeId results_id =
      results_view_->GetViewAccessibility().GetUniqueId();
  results_view_->GetViewAccessibility().SetPopupForId(textfield_id);
  textfield_->GetViewAccessibility().SetControlIds({results_id});
  textfield_->GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kListbox);
  textfield_->GetViewAccessibility().SetIsExpanded();

  appearance_signal_source_ =
      std::make_unique<appearance::AppearanceRuntimeSignalSource>(
          prefs, base::BindRepeating(&CommandBarView::OnAppearanceChanged,
                                     weak_ptr_factory_.GetWeakPtr()));
  OnAppearanceChanged(appearance_signal_source_->policy());
}

CommandBarView::~CommandBarView() {
  if (textfield_) {
    textfield_->SetController(nullptr);
  }
  if (destroyed_callback_) {
    std::move(destroyed_callback_).Run();
  }
}

void CommandBarView::OnThemeChanged() {
  views::View::OnThemeChanged();
  if (const ui::ColorProvider* const provider = GetColorProvider()) {
    textfield_->SetBackgroundColor(
        ResolveCommandBarColor(*provider, CommandBarColor::kInputFill));
  }
  // Light and dark appearance use different panel surfaces.
  if (appearance_signal_source_) {
    ReapplyAppearance();
  }
}

void CommandBarView::OnAppearanceChanged(
    const appearance::GlassPolicy& policy) {
  const ui::ColorProvider* const provider = GetColorProvider();
  if (!provider || !IsCommandBarDarkAppearance(*provider)) {
    // Bubble panels are separate windows: native glass behind the visible
    // panel, a light Views veil on top, opaque under every fallback.
    panel_material_.Apply(this, policy);
    return;
  }
  appearance::GlassPolicy opaque = policy;
  opaque.enabled = false;
  panel_material_.Apply(this, opaque);
  views::Widget* const widget = GetWidget();
  views::View* const panel =
      widget && widget->client_view()
          ? static_cast<views::View*>(widget->client_view())
          : this;
  panel->SetBackground(CreateCommandBarSurface(
      CommandBarColor::kPanel, visual_style::kCommandBarCornerRadius));
}

void CommandBarView::SetInitialQuery(std::u16string query,
                                     bool prefer_input_fallback) {
  textfield_->SetText(query);
  typed_text_ = query;
  inline_completion_.clear();
  RebuildSuggestions(prefer_input_fallback);
  textfield_->SelectAll(/*reversed=*/false);
}

void CommandBarView::FocusInput() {
  textfield_->RequestFocus();
}

void CommandBarView::ReapplyAppearance() {
  OnAppearanceChanged(appearance_signal_source_->policy());
}

void CommandBarView::RefreshSuggestions() {
  std::optional<CommandBarSuggestion> selected_suggestion;
  bool selected_row_had_focus = false;
  const bool selected_by_user = selection_by_user_;
  if (selected_index_.has_value() && *selected_index_ < suggestions_.size() &&
      *selected_index_ < rows_.size()) {
    selected_suggestion = suggestions_[*selected_index_];
    selected_row_had_focus = rows_[*selected_index_]->HasFocus();
  }
  // One preview update for the whole refresh, after the selection settled.
  refreshing_ = true;
  RebuildSuggestions(/*prefer_input_fallback=*/false);
  // An untouched default selection follows the new default (a web result
  // that arrived after the keystroke).
  if (selected_suggestion.has_value() &&
      !(selected_suggestion->is_default && !selected_row_had_focus &&
        !selected_by_user)) {
    const auto selected = std::ranges::find_if(
        suggestions_, [&selected_suggestion](const CommandBarSuggestion& item) {
          return HasSameSuggestionIdentity(*selected_suggestion, item);
        });
    if (selected != suggestions_.end()) {
      SelectIndex(static_cast<size_t>(selected - suggestions_.begin()),
                  selected_row_had_focus, selected_by_user);
    } else if (selected_row_had_focus) {
      textfield_->RequestFocus();
    }
  }
  refreshing_ = false;
  UpdatePreview();
}

void CommandBarView::SetPreviewCallback(PreviewCallback preview_callback) {
  preview_callback_ = std::move(preview_callback);
}

void CommandBarView::HoverResultForTesting(size_t index,
                                           const gfx::Point& screen_point) {
  OnResultPointer(index, screen_point);
}

void CommandBarView::SetCursorPointProviderForTesting(
    base::RepeatingCallback<gfx::Point()> provider) {
  cursor_point_provider_ = std::move(provider);
}

views::View* CommandBarView::row_for_testing(size_t index) const {
  return index < rows_.size() ? rows_[index].get() : nullptr;
}

bool CommandBarView::row_selected_for_testing(size_t index) const {
  return index < rows_.size() && rows_[index]->selected_for_testing();
}

bool CommandBarView::HandleKeyEventForTesting(const ui::KeyEvent& event) {
  return HandleKeyEvent(textfield_, event);
}

bool CommandBarView::input_focus_ring_showing_for_testing() const {
  return input_focus_ring_ && input_focus_ring_->IsShowingForTesting();
}

bool CommandBarView::HandleResultKeyEventForTesting(size_t index,
                                                    const ui::KeyEvent& event) {
  return HandleResultKeyEvent(index, event);
}

void CommandBarView::ContentsChanged(views::Textfield* sender,
                                     const std::u16string& new_contents) {
  CHECK_EQ(sender, textfield_);
  RebuildSuggestions(/*prefer_input_fallback=*/false);
  ApplyInlineCompletion();
}

bool CommandBarView::HandleKeyEvent(views::Textfield* sender,
                                    const ui::KeyEvent& key_event) {
  if (sender != textfield_ || key_event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (IsForcedSearchKey(key_event)) {
    return AcceptForcedSearch();
  }
  switch (key_event.key_code()) {
    case ui::VKEY_DOWN:
      return MoveSelection(/*delta=*/1, /*request_focus=*/false);
    case ui::VKEY_UP:
      return MoveSelection(/*delta=*/-1, /*request_focus=*/false);
    case ui::VKEY_TAB:
      if (!HasOnlyTabTraversalModifiers(key_event)) {
        return false;
      }
      if (key_event.IsShiftDown() && site_search_provider_) {
        LeaveSiteSearchMode();
        return true;
      }
      if (!key_event.IsShiftDown() && EnterSiteSearchMode()) {
        return true;
      }
      // Keep native focus in the text field so typing can continue after
      // cycling. SelectIndex() publishes the highlighted option as the
      // textfield's active descendant for assistive technology.
      return MoveSelection(key_event.IsShiftDown() ? -1 : 1,
                           /*request_focus=*/false);
    case ui::VKEY_RETURN:
      accept_override_ =
          ReturnKeyDisposition(key_event.IsShiftDown(), key_event.IsAltDown());
      return AcceptSelection();
    case ui::VKEY_BACK:
      if (site_search_provider_ && textfield_->GetText().empty()) {
        LeaveSiteSearchMode();
        return true;
      }
      return false;
    case ui::VKEY_ESCAPE:
      CloseCommandBar();
      return true;
    default:
      return false;
  }
}

bool CommandBarView::AcceptSelection() {
  if (!selected_index_.has_value() || *selected_index_ >= suggestions_.size()) {
    // Nothing was accepted, so the modifier of this Return must not reach a
    // later click on a result.
    accept_override_.reset();
    return false;
  }
  const CommandBarSuggestion suggestion = suggestions_[*selected_index_];
  if (suggestion.kind == CommandBarSuggestionKind::kSiteSearchProvider) {
    accept_override_.reset();
    return EnterSiteSearchMode();
  }
  const std::u16string input(textfield_->GetText());
  const base::WeakPtr<CommandBarView> weak_this =
      weak_ptr_factory_.GetWeakPtr();
  // The callback can synchronously close the bubble. Copy it before Run() so
  // its bind state survives destruction of this View during the invocation.
  const ExecuteCallback execute_callback = execute_callback_;
  if (!execute_callback.Run(suggestion, input)) {
    if (weak_this) {
      weak_this->accept_override_.reset();
    }
    return false;
  }
  // Cross-window activation and focus-changing browser commands can close and
  // destroy the bubble synchronously inside the execution callback.
  if (weak_this) {
    weak_this->CloseCommandBar();
  }
  return true;
}

void CommandBarView::ScheduleAcceptSelection() {
  // A focused row receives its key event on the row itself. Defer execution so
  // an activating suggestion may close the command bar without deleting that
  // row while Views is still dispatching through CommandBarResultRow.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<CommandBarView> command_bar) {
                       if (command_bar) {
                         command_bar->AcceptSelection();
                       }
                     },
                     weak_ptr_factory_.GetWeakPtr()));
}

bool CommandBarView::HandleResultKeyEvent(size_t index,
                                          const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  switch (event.key_code()) {
    case ui::VKEY_DOWN:
      SelectIndex(index, /*request_focus=*/false);
      return MoveSelection(/*delta=*/1, /*request_focus=*/true);
    case ui::VKEY_UP:
      SelectIndex(index, /*request_focus=*/false);
      return MoveSelection(/*delta=*/-1, /*request_focus=*/true);
    case ui::VKEY_TAB:
      if (!HasOnlyTabTraversalModifiers(event)) {
        return false;
      }
      SelectIndex(index, /*request_focus=*/false);
      if (!event.IsShiftDown() &&
          suggestions_[index].kind ==
              CommandBarSuggestionKind::kSiteSearchProvider) {
        // Entering the mode destroys this row; defer until its dispatch ends.
        ScheduleAcceptSelection();
        return true;
      }
      return MoveSelection(event.IsShiftDown() ? -1 : 1,
                           /*request_focus=*/true);
    case ui::VKEY_RETURN:
      SelectIndex(index, /*request_focus=*/false);
      accept_override_ =
          ReturnKeyDisposition(event.IsShiftDown(), event.IsAltDown());
      ScheduleAcceptSelection();
      return true;
    case ui::VKEY_ESCAPE:
      CloseCommandBar();
      return true;
    default:
      return false;
  }
}

void CommandBarView::CloseCommandBar() {
  // Keep the full-window scrim and panel animation in lockstep. Copy the
  // callback because it may synchronously destroy this view.
  const base::RepeatingClosure close_callback = close_callback_;
  if (close_callback) {
    close_callback.Run();
    return;
  }
  if (GetWidget()) {
    GetWidget()->Close();
  }
}

}  // namespace ahoi
