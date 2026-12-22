// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_decorations.h"

#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/ui/dialog_style.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/strings/strcat.h"
#include "chrome/grit/generated_resources.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"

namespace ahoi {

namespace {

// Keys are symbols, as on the Mac keyboard; only the actions are words.
constexpr char16_t kUpDownKeys[] = u"↑ ↓";
constexpr char16_t kAcceptKey[] = u"↵";
constexpr char16_t kEscapeKey[] = u"esc";
constexpr char16_t kTabKey[] = u"⇥";

// One hint as plain text: "↑ ↓ Auswählen".
views::View *AddHint(views::View &row, const char16_t *keys,
                     int action_message_id) {
  return row.AddChildView(std::make_unique<CommandBarLabel>(
      base::StrCat({keys, u" ", l10n_util::GetStringUTF16(action_message_id)}),
      CommandBarColor::kMutedText,
      visual_style::kCommandBarResultOriginFontSize));
}

bool HasKeyboardFocusWithin(const views::View *shell) {
  const views::FocusManager *focus_manager = shell->GetFocusManager();
  if (!focus_manager) {
    return false;
  }
  const views::View *focused = focus_manager->GetFocusedView();
  return focused && shell->Contains(focused) &&
         focus_manager->focus_change_reason() ==
             views::FocusManager::FocusChangeReason::kFocusTraversal;
}

} // namespace

CommandBarKeyHintsView::CommandBarKeyHintsView() {
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical));
  AddChildView(std::make_unique<CommandBarDivider>(
      CommandBarColor::kFooterDivider,
      gfx::Insets::TLBR(visual_style::kCommandBarFooterDividerMargin, 0, 0,
                        0)));

  auto *row = AddChildView(std::make_unique<views::View>());
  auto *layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(visual_style::kCommandBarFooterTopInset,
                        visual_style::kCommandBarResultHorizontalInset,
                        visual_style::kCommandBarFooterBottomInset,
                        visual_style::kCommandBarResultHorizontalInset),
      visual_style::kCommandBarFooterGroupSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  AddHint(*row, kUpDownKeys, IDS_AHOI_COMMAND_BAR_HINT_SELECT);
  AddHint(*row, kAcceptKey, IDS_AHOI_COMMAND_BAR_HINT_OPEN);
  // Tab enters website search on a "Search <site>" row only.
  site_search_hint_ =
      AddHint(*row, kTabKey, IDS_AHOI_COMMAND_BAR_HINT_SITE_SEARCH);
  site_search_hint_->SetVisible(false);
  AddHint(*row, kEscapeKey, IDS_AHOI_COMMAND_BAR_HINT_CLOSE);

  GetViewAccessibility().SetIsIgnored(true);
}

CommandBarKeyHintsView::~CommandBarKeyHintsView() = default;

void CommandBarKeyHintsView::SetSiteSearchAvailable(bool available) {
  if (site_search_hint_ && site_search_hint_->GetVisible() != available) {
    site_search_hint_->SetVisible(available);
  }
}

BEGIN_METADATA(CommandBarKeyHintsView)
END_METADATA

std::unique_ptr<CommandBarKeyHintsView> CreateCommandBarKeyHints() {
  return std::make_unique<CommandBarKeyHintsView>();
}

void ConfigureCommandBarBubble(views::BubbleDialogDelegate &delegate,
                               int corner_radius, int shadow_elevation) {
  // An elevation draws the Material shadow without the stroke
  // (ShouldDrawStrokeForArgs), and a STANDARD_SHADOW bubble gets no window
  // server shadow (Widget::InitParams::ShadowType::kNone).
  delegate.set_shadow_config({
      .shadow_type = views::BubbleBorder::STANDARD_SHADOW,
      .elevation = shadow_elevation,
  });
  delegate.set_use_round_corners(true);
  delegate.set_corner_radius(corner_radius);
}

std::unique_ptr<views::View> CreateCommandBarGroupHeader(std::u16string title,
                                                         std::u16string detail,
                                                         int top_inset) {
  auto header = std::make_unique<views::View>();
  auto *layout = header->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(top_inset,
                        visual_style::kCommandBarResultHorizontalInset,
                        visual_style::kCommandBarGroupHeaderBottomInset,
                        visual_style::kCommandBarResultHorizontalInset)));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  // Views has no letter spacing; the capitals carry the header.
  auto *label = header->AddChildView(std::make_unique<CommandBarLabel>(
      base::i18n::ToUpper(title), CommandBarColor::kSectionText,
      visual_style::kCommandBarGroupHeaderFontSize,
      gfx::Font::Weight::SEMIBOLD));
  layout->SetFlexForView(label, 1);
  if (!detail.empty()) {
    auto *source = header->AddChildView(std::make_unique<CommandBarLabel>(
        std::move(detail), CommandBarColor::kSectionText,
        visual_style::kCommandBarGroupHeaderFontSize));
    source->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  }
  // The rows announce their own group ("Web suggestion"); the header is
  // presentation only.
  header->GetViewAccessibility().SetIsIgnored(true);
  return header;
}

CommandBarInputFocusRing::CommandBarInputFocusRing(views::View *shell,
                                                   views::View *field)
    : shell_(shell) {
  CHECK(shell_);
  CHECK(field);
  CHECK(shell_->Contains(field));
  views::InstallRoundRectHighlightPathGenerator(
      shell_, gfx::Insets(), visual_style::kCommandBarInputCornerRadius);
  views::FocusRing::Install(shell_);
  views::FocusRing *const ring = views::FocusRing::Get(shell_);
  ring->SetHasFocusPredicate(base::BindRepeating(&HasKeyboardFocusWithin));
  dialog_style::StyleFocusRing(*shell_);
  observation_.Observe(field);
}

CommandBarInputFocusRing::~CommandBarInputFocusRing() = default;

bool CommandBarInputFocusRing::IsShowingForTesting() const {
  const views::FocusRing *const ring =
      shell_ ? views::FocusRing::Get(shell_) : nullptr;
  return ring && ring->GetVisible();
}

void CommandBarInputFocusRing::OnViewFocused(views::View *observed_view) {
  Refresh();
}

void CommandBarInputFocusRing::OnViewBlurred(views::View *observed_view) {
  Refresh();
}

void CommandBarInputFocusRing::OnViewIsDeleting(views::View *observed_view) {
  observation_.Reset();
  shell_ = nullptr;
}

void CommandBarInputFocusRing::Refresh() {
  if (views::FocusRing *const ring =
          shell_ ? views::FocusRing::Get(shell_) : nullptr) {
    ring->Refresh();
  }
}

} // namespace ahoi
