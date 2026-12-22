// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// List construction and selection stay separate from text input and command
// acceptance so the command palette's result behavior remains compact.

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
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "base/trace_event/trace_event.h"
#include "chrome/grit/generated_resources.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/textfield/textfield.h"

namespace ahoi {

namespace {

constexpr size_t kMaximumSuggestionCount = 5u + kMaximumWebSuggestions;

}  // namespace

void CommandBarView::RebuildSuggestions(bool prefer_input_fallback) {
  TRACE_EVENT("browser", "Ahoi.CommandBar.RebuildSuggestions");
  const std::u16string input = TypedText();
  suggestions_ = suggestions_callback_.Run(input);
  if (suggestions_.size() > kMaximumSuggestionCount) {
    suggestions_.resize(kMaximumSuggestionCount);
  }
  textfield_->GetViewAccessibility().ClearActiveDescendant();
  selected_index_.reset();
  key_hints_->SetSiteSearchAvailable(false);
  rows_.clear();
  results_view_->RemoveAllChildViews();

  selection_by_user_ = false;
  pointer_origin_ =
      cursor_point_provider_ ? std::make_optional(cursor_point_provider_.Run())
      : display::Screen::Get()
          ? std::make_optional(display::Screen::Get()->GetCursorScreenPoint())
          : std::nullopt;
  pointer_armed_ = false;
  for (size_t index = 0; index < suggestions_.size(); ++index) {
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
  if (selected_index_ && index != selected_index_ &&
      *selected_index_ < rows_.size()) {
    rows_[*selected_index_]->SetCommandBarSelected(false);
  }
  selected_index_ = index;
  key_hints_->SetSiteSearchAvailable(
      selected_index_.has_value() && *selected_index_ < suggestions_.size() &&
      suggestions_[*selected_index_].kind ==
          CommandBarSuggestionKind::kSiteSearchProvider);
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
  if (index != selected_index_ || !selection_by_user_) {
    SelectIndex(index, /*request_focus=*/false, /*by_user=*/true);
  }
}

}  // namespace ahoi
