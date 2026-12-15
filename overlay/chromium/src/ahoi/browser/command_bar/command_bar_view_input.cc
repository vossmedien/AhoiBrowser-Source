// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_view.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_inline_completion.h"
#include "ahoi/browser/command_bar/command_bar_search_rows.h"

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/grit/generated_resources.h"
#include "components/omnibox/browser/omnibox_text_util.h"
#include "components/strings/grit/components_strings.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/dragdrop/os_exchange_data_provider.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/gfx/range/range.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/touch_selection/touch_editing_controller.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"

namespace ahoi {

void CommandBarView::OnBeforePaste(
    views::Textfield* sender,
    base::OnceCallback<void(std::optional<std::u16string>)> callback) {
  CHECK_EQ(sender, textfield_);
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, /*data_dst=*/std::nullopt,
      base::BindOnce(
          [](base::OnceCallback<void(std::optional<std::u16string>)> callback,
             std::u16string text) {
            std::move(callback).Run(omnibox::SanitizeTextForPaste(text));
          },
          std::move(callback)));
}

void CommandBarView::UpdateContextMenu(ui::SimpleMenuModel* menu_contents) {
  // "Einfügen und öffnen" right after "Einfügen", enabled like it.
  const std::optional<size_t> paste = menu_contents->GetIndexOfCommandId(
      std::to_underlying(ui::TouchEditable::MenuCommands::kPaste));
  if (paste.has_value()) {
    menu_contents->InsertItemAt(*paste + 1u, IDC_PASTE_AND_GO,
                                l10n_util::GetStringUTF16(
                                    IDS_PASTE_AND_GO_EMPTY));
  }
}

void CommandBarView::PasteAndGo() {
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, /*data_dst=*/std::nullopt,
      base::BindOnce(&CommandBarView::OnPasteAndGoText,
                     weak_ptr_factory_.GetWeakPtr()));
}

void CommandBarView::OnPasteAndGoText(std::u16string text) {
  // Sanitized like an ordinary paste: no line breaks, no javascript: scheme.
  const std::u16string sanitized = omnibox::SanitizeTextForPaste(text);
  if (base::TrimWhitespace(sanitized, base::TRIM_ALL).empty()) {
    return;
  }
  textfield_->SetText(sanitized);
  typed_text_ = sanitized;
  inline_completion_.clear();
  // The pasted text itself is the default, as when the bar opens with it.
  RebuildSuggestions(/*prefer_input_fallback=*/true);
  AcceptSelection();
}

void CommandBarView::ApplyInlineCompletion() {
  const std::u16string current(textfield_->GetText());
  const gfx::Range selection = textfield_->GetSelectedRange();
  const bool caret_at_end =
      selection.is_empty() && selection.end() == current.size();
  // "Suche zuerst" or a `!bang` make Return search: an address completion
  // would only mislead there.
  const bool search_is_default =
      std::ranges::any_of(suggestions_, [](const CommandBarSuggestion& row) {
        return row.is_default &&
               (row.kind == CommandBarSuggestionKind::kForcedSearch ||
                row.kind == CommandBarSuggestionKind::kBang);
      });
  const bool offer = !site_search_provider_ && !search_is_default &&
                     !textfield_->IsIMEComposing() &&
                     ShouldOfferInlineCompletion(typed_text_, current,
                                                 caret_at_end);
  typed_text_ = current;
  inline_completion_.clear();
  if (!offer) {
    return;
  }
  std::u16string completion = ComputeInlineCompletion(current, suggestions_);
  if (completion.empty()) {
    return;
  }
  inline_completion_ = std::move(completion);
  // SetText() does not notify ContentsChanged(). The rows stay those of the
  // typed text; Return on the address row opens the completed address because
  // AcceptSelection() hands over the whole field text.
  textfield_->SetText(current + inline_completion_);
  textfield_->SetSelectedRange(
      gfx::Range(current.size(), current.size() + inline_completion_.size()));
}

std::u16string CommandBarView::TypedText() const {
  const std::u16string text(textfield_->GetText());
  const gfx::Range selection = textfield_->GetSelectedRange();
  if (inline_completion_.empty() || selection.GetMax() != text.size() ||
      selection.length() != inline_completion_.size()) {
    return text;
  }
  return std::u16string(TextWithoutInlineCompletion(text, inline_completion_));
}

bool CommandBarView::AcceptForcedSearch() {
  if (site_search_provider_) {
    // Inside a site search the typed text is searched there already.
    return AcceptSelection();
  }
  const std::u16string typed = TypedText();
  const std::optional<CommandBarSuggestion> search =
      BuildForcedSearchRow(typed, /*engine_name=*/u"",
                           /*german_labels=*/false);
  if (!search.has_value()) {
    return false;
  }
  const base::WeakPtr<CommandBarView> weak_this =
      weak_ptr_factory_.GetWeakPtr();
  // As in AcceptSelection(): the callback may destroy this View.
  const ExecuteCallback execute_callback = execute_callback_;
  if (!execute_callback.Run(*search, typed)) {
    return false;
  }
  if (weak_this) {
    weak_this->CloseCommandBar();
  }
  return true;
}

views::View::DropCallback CommandBarView::CreateDropCallback(
    const ui::DropTargetEvent& event) {
  if (textfield_->HasTextBeingDragged()) {
    return base::NullCallback();
  }
  return base::BindOnce(&CommandBarView::PerformDrop,
                        weak_ptr_factory_.GetWeakPtr());
}

bool CommandBarView::EnterSiteSearchMode() {
  if (site_search_provider_ || !selected_index_ ||
      *selected_index_ >= suggestions_.size()) {
    return false;
  }
  const auto& suggestion = suggestions_[*selected_index_];
  if (suggestion.kind != CommandBarSuggestionKind::kSiteSearchProvider ||
      !suggestion.site_search_provider) {
    return false;
  }
  site_search_provider_ = suggestion.site_search_provider;
  query_before_site_search_ = textfield_->GetText();
  accept_override_.reset();
  const std::u16string mode_name = l10n_util::GetStringFUTF16(
      IDS_OMNIBOX_KEYWORD_TEXT_MD, site_search_provider_->name);
  site_search_label_->SetText(mode_name);
  site_search_label_->SetVisible(true);
  textfield_->SetPlaceholderText(mode_name);
  textfield_->SetAccessibleName(mode_name);
  textfield_->SetText(u"");
  RebuildSuggestions(/*prefer_input_fallback=*/false);
  textfield_->RequestFocus();
  return true;
}

void CommandBarView::LeaveSiteSearchMode() {
  site_search_provider_.reset();
  site_search_label_->SetVisible(false);
  textfield_->SetPlaceholderText(initial_placeholder_);
  textfield_->SetAccessibleName(initial_placeholder_);
  textfield_->SetText(query_before_site_search_);
  RebuildSuggestions(/*prefer_input_fallback=*/false);
  textfield_->RequestFocus();
  textfield_->SelectAll(/*reversed=*/false);
}

void CommandBarView::PerformDrop(
    const ui::DropTargetEvent& event,
    ui::mojom::DragOperation& output_drag_op,
    std::unique_ptr<ui::LayerTreeOwner> drag_image_layer_owner) {
  std::u16string text;
  const std::vector<ui::ClipboardUrlInfo> url_infos =
      event.data().GetURLs(ui::FilenameToURLPolicy::CONVERT_FILENAMES);
  if (!url_infos.empty()) {
    text = base::UTF8ToUTF16(url_infos.front().url.spec());
  } else if (const std::optional<std::u16string> dropped_text =
                 event.data().GetString()) {
    text = base::CollapseWhitespace(*dropped_text, true);
  } else {
    output_drag_op = ui::mojom::DragOperation::kNone;
    return;
  }

  textfield_->SetText(omnibox::StripJavascriptSchemas(text));
  RebuildSuggestions(/*prefer_input_fallback=*/false);
  textfield_->SelectAll(/*reversed=*/false);
  output_drag_op = ui::mojom::DragOperation::kCopy;
}

}  // namespace ahoi
