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

// Five local rows plus the opt-in web group.
constexpr size_t kMaximumSuggestionCount = 5u + kMaximumWebSuggestions;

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
  // The panel surface belongs to OnAppearanceChanged(). Child rows remain
  // independent so selection/hover cards stay readable in glass mode.
  SetBackground(nullptr);
  GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);

  auto input_shell = std::make_unique<views::View>();
  input_shell->SetPreferredSize(
      gfx::Size(visual_style::kCommandBarContentWidth,
                visual_style::kCommandBarInputHeight));
  input_shell->SetBackground(
      CreateCommandBarSurface(CommandBarColor::kInputFill,
                              visual_style::kCommandBarInputCornerRadius));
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

  textfield_ =
      input_shell->AddChildView(std::make_unique<CommandBarTextfield>(
          base::BindRepeating(&CommandBarView::PasteAndGo,
                              base::Unretained(this))));
  textfield_->SetController(this);
  textfield_->SetPlaceholderText(placeholder);
  textfield_->SetAccessibleName(placeholder);
  textfield_->SetBorder(nullptr);
  textfield_->SetFontList(CommandBarFont(
      visual_style::kCommandBarInputFontSize, gfx::Font::Weight::MEDIUM));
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
  AddChildView(CreateCommandBarKeyHints());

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
  // Dark appearance: the design's opaque #232529 panel. The material stays
  // opaque (no native glass) and the panel paints the command bar surface.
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
      accept_override_ = ReturnKeyDisposition(key_event.IsShiftDown(),
                                              key_event.IsAltDown());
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

void CommandBarView::RebuildSuggestions(bool prefer_input_fallback) {
  // Measured by tools/perf (PERF-03): keystroke to rebuilt result rows.
  TRACE_EVENT("browser", "Ahoi.CommandBar.RebuildSuggestions");
  // A shown inline completion is no query: the rows stay those of the typed
  // text, and no completed address reaches the suggest service.
  const std::u16string input = TypedText();
  suggestions_ = suggestions_callback_.Run(input);
  if (suggestions_.size() > kMaximumSuggestionCount) {
    suggestions_.resize(kMaximumSuggestionCount);
  }
  // Clear the relation before destroying its previous target. Besides keeping
  // the accessibility tree coherent during replacement, resetting the index
  // prevents SelectIndex() from applying old selection state to a new row.
  textfield_->GetViewAccessibility().ClearActiveDescendant();
  selected_index_.reset();
  rows_.clear();
  results_view_->RemoveAllChildViews();

  selection_by_user_ = false;
  // Rows built under a resting pointer must not take the selection from it.
  pointer_origin_ = cursor_point_provider_
                        ? std::make_optional(cursor_point_provider_.Run())
                    : display::Screen::Get()
                        ? std::make_optional(
                              display::Screen::Get()->GetCursorScreenPoint())
                        : std::nullopt;
  pointer_armed_ = false;
  for (size_t index = 0; index < suggestions_.size(); ++index) {
    // Headers and the hairline between the groups are no options, so the
    // list's positions run on across both groups.
    const CommandBarSuggestion& current = suggestions_[index];
    const CommandBarSuggestion* const previous =
        index > 0u ? &suggestions_[index - 1u] : nullptr;
    if (current.group != CommandBarSuggestionGroup::kNone &&
        (!previous || previous->group != current.group)) {
      AddGroupHeader(current.group, current);
    } else if (current.group == CommandBarSuggestionGroup::kNone && previous &&
               IsWebSuggestion(*previous) != IsWebSuggestion(current)) {
      AddGroupHeader(CommandBarSuggestionGroup::kNone, current);
    }
    auto row = std::make_unique<CommandBarResultRow>(
        suggestions_[index],
        base::BindRepeating(
            [](base::WeakPtr<CommandBarView> command_bar, size_t row_index,
               const ui::Event&) {
              if (!command_bar) {
                return;
              }
              command_bar->SelectIndex(row_index, /*request_focus=*/false);
              // Executing a result may activate another window or create a
              // native tab, either of which can synchronously destroy this
              // bubble. Run after Button::NotifyClick() has unwound so Cocoa
              // never continues dispatching through a deleted result row.
              base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE,
                  base::BindOnce(
                      [](base::WeakPtr<CommandBarView> deferred_bar) {
                        if (deferred_bar) {
                          deferred_bar->AcceptSelection();
                        }
                      },
                      command_bar));
            },
            weak_ptr_factory_.GetWeakPtr(), index),
        base::BindRepeating(&CommandBarView::OnResultPointer,
                            base::Unretained(this), index),
        base::BindRepeating(&CommandBarView::HandleResultKeyEvent,
                            base::Unretained(this), index));
    row->GetViewAccessibility().SetPosInSet(static_cast<int>(index + 1));
    row->GetViewAccessibility().SetSetSize(
        static_cast<int>(suggestions_.size()));
    rows_.push_back(results_view_->AddChildView(std::move(row)));
  }

  std::optional<size_t> selection;
  if (!suggestions_.empty()) {
    // The marked default; without one the first row that is no engine
    // suggestion or guessed site, which never become the Enter target
    // implicitly.
    auto default_row =
        std::ranges::find_if(suggestions_, &CommandBarSuggestion::is_default);
    if (default_row == suggestions_.end()) {
      default_row = std::ranges::find_if_not(suggestions_, &IsWebSuggestion);
    }
    if (default_row != suggestions_.end()) {
      selection = static_cast<size_t>(default_row - suggestions_.begin());
    }
    if (prefer_input_fallback) {
      const auto it = std::ranges::find(
          suggestions_, CommandBarSuggestionKind::kInputFallback,
          &CommandBarSuggestion::kind);
      if (it != suggestions_.end()) {
        selection = static_cast<size_t>(it - suggestions_.begin());
      }
    }
  }
  SelectIndex(selection, /*request_focus=*/false);
  if (!refreshing_) {
    UpdatePreview();
  }
  results_view_->InvalidateLayout();
  InvalidateLayout();
  // InvalidateLayout() alone only begins a compositor frame; without damage
  // it ends as "no update" and the new rows waited for an unrelated paint
  // such as the caret blink (Crest H3 trace on build 45: ~350-410 ms).
  SchedulePaint();
}

void CommandBarView::AddGroupHeader(CommandBarSuggestionGroup group,
                                    const CommandBarSuggestion& first_row) {
  if (group != CommandBarSuggestionGroup::kWeb && !rows_.empty()) {
    results_view_->AddChildView(std::make_unique<CommandBarDivider>(
        CommandBarColor::kDivider,
        gfx::Insets::VH(visual_style::kCommandBarDividerVerticalMargin,
                        visual_style::kCommandBarDividerHorizontalMargin)));
  }
  if (group == CommandBarSuggestionGroup::kWeb) {
    results_view_->AddChildView(CreateCommandBarGroupHeader(
        l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_GROUP_WEB),
        first_row.engine_name.empty()
            ? std::u16string()
            : l10n_util::GetStringFUTF16(IDS_AHOI_COMMAND_BAR_GROUP_WEB_SOURCE,
                                         first_row.engine_name),
        visual_style::kCommandBarGroupHeaderTopInset));
  } else if (group == CommandBarSuggestionGroup::kLocal) {
    results_view_->AddChildView(CreateCommandBarGroupHeader(
        l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_GROUP_LOCAL),
        std::u16string(), visual_style::kCommandBarLocalGroupHeaderTopInset));
  }
}

void CommandBarView::UpdatePreview() {
  if (!preview_callback_) {
    return;
  }
  if (selection_by_user_ && selected_index_.has_value() &&
      *selected_index_ < suggestions_.size() &&
      *selected_index_ < rows_.size()) {
    preview_callback_.Run(&suggestions_[*selected_index_],
                          rows_[*selected_index_].get());
  } else {
    preview_callback_.Run(nullptr, nullptr);
  }
}

void CommandBarView::SelectIndex(std::optional<size_t> index,
                                 bool request_focus,
                                 bool by_user) {
  if (index.has_value() && *index >= rows_.size()) {
    index.reset();
  }
  const bool changed =
      index != selected_index_ || by_user != selection_by_user_;
  selection_by_user_ = by_user && index.has_value();
  if (selected_index_.has_value() && *selected_index_ < rows_.size()) {
    rows_[*selected_index_]->SetCommandBarSelected(false);
  }

  selected_index_ = index;
  if (!selected_index_.has_value()) {
    textfield_->GetViewAccessibility().ClearActiveDescendant();
    if (changed && !refreshing_) {
      UpdatePreview();
    }
    return;
  }

  CommandBarResultRow* row = rows_[*selected_index_];
  row->SetCommandBarSelected(true);
  row->ScrollViewToVisible();
  textfield_->GetViewAccessibility().SetActiveDescendant(*row);
  if (request_focus) {
    row->RequestFocus();
  }
  if (changed && !refreshing_) {
    UpdatePreview();
  }
}

bool CommandBarView::MoveSelection(int delta, bool request_focus) {
  if (rows_.empty()) {
    return false;
  }
  const int row_count = static_cast<int>(rows_.size());
  int selected = selected_index_.has_value()
                     ? static_cast<int>(*selected_index_)
                     : (delta > 0 ? -1 : 0);
  selected = (selected + delta + row_count) % row_count;
  SelectIndex(static_cast<size_t>(selected), request_focus, /*by_user=*/true);
  return true;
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

void CommandBarView::OnResultPointer(size_t index,
                                     std::optional<gfx::Point> screen_point) {
  if (screen_point.has_value() && !pointer_armed_) {
    if (!pointer_origin_.has_value()) {
      pointer_origin_ = screen_point;
      return;
    }
    const gfx::Vector2d moved = *screen_point - *pointer_origin_;
    if (std::abs(moved.x()) < kHoverSlop && std::abs(moved.y()) < kHoverSlop) {
      return;
    }
    pointer_armed_ = true;
  }
  SelectIndex(index, /*request_focus=*/false, /*by_user=*/true);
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
