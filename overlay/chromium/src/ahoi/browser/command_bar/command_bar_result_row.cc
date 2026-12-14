// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_result_row.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/strings/strcat.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"

namespace ahoi {

namespace {

constexpr char16_t kAcceptKeycap[] = u"↵";  // A keycap, never "Return".

std::u16string AccessibleRowName(const CommandBarSuggestion& suggestion) {
  std::u16string name = suggestion.title;
  for (const std::u16string* part :
       {&suggestion.subtitle, &suggestion.secondary_text}) {
    if (!part->empty()) {
      name = base::StrCat({name, u", ", *part});
    }
  }
  return name;
}

const gfx::VectorIcon& FallbackIcon(const CommandBarSuggestion& suggestion) {
  if (suggestion.item.has_value() &&
      suggestion.item->type == CommandItemType::kFolder) {
    return vector_icons::kFolderFlippableIcon;
  }
  switch (suggestion.kind) {
    case CommandBarSuggestionKind::kLocalItem:
    case CommandBarSuggestionKind::kBookmark:
    case CommandBarSuggestionKind::kWebNavigation:
    case CommandBarSuggestionKind::kWebGuessedSite:
      return vector_icons::kGlobeIcon;
    case CommandBarSuggestionKind::kCalculatorResult:
      return vector_icons::kContentCopyIcon;
    case CommandBarSuggestionKind::kNewDocument:
      return vector_icons::kAddWeight500CustomIcon;
    default:
      return vector_icons::kSearchIcon;
  }
}

// Searches with the default engine: queries and the search for the typed
// text (an address has a destination instead).
bool IsEngineSearch(const CommandBarSuggestion& suggestion) {
  return suggestion.kind == CommandBarSuggestionKind::kWebQuery ||
         suggestion.kind == CommandBarSuggestionKind::kForcedSearch ||
         (suggestion.kind == CommandBarSuggestionKind::kInputFallback &&
          !suggestion.destination_url.has_value());
}

gfx::Font::Weight TitleWeight(CommandBarSuggestionKind kind) {
  switch (kind) {
    case CommandBarSuggestionKind::kWebNavigation:
    case CommandBarSuggestionKind::kWebGuessedSite:
    case CommandBarSuggestionKind::kCalculatorResult:
      return gfx::Font::Weight::SEMIBOLD;
    case CommandBarSuggestionKind::kNewDocument:
    case CommandBarSuggestionKind::kBang:
    case CommandBarSuggestionKind::kForcedSearch:
    case CommandBarSuggestionKind::kInputFallback:
    case CommandBarSuggestionKind::kSiteSearchProvider:
    case CommandBarSuggestionKind::kSiteSearch:
      return gfx::Font::Weight::MEDIUM;
    case CommandBarSuggestionKind::kWebQuery:
    case CommandBarSuggestionKind::kLocalItem:
    case CommandBarSuggestionKind::kBookmark:
      return gfx::Font::Weight::NORMAL;
  }
  return gfx::Font::Weight::NORMAL;
}

CommandBarColor TitleColor(const CommandBarSuggestion& suggestion) {
  if (suggestion.is_active_tab) {
    return CommandBarColor::kActiveTabAccent;
  }
  switch (suggestion.kind) {
    case CommandBarSuggestionKind::kWebQuery:
      return CommandBarColor::kQueryText;
    case CommandBarSuggestionKind::kLocalItem:
    case CommandBarSuggestionKind::kBookmark:
      return CommandBarColor::kLocalTitle;
    default:
      return CommandBarColor::kText;
  }
}

// Favicons fill the 20 box with rounded corners, engine icons sit on a white
// disc, and vector icons keep their 18 inside the box.
void ConfigureRowIcon(views::ImageView& icon,
                      const CommandBarSuggestion& suggestion) {
  constexpr int kBox = visual_style::kCommandBarResultIconBoxSize;
  icon.SetPreferredSize(gfx::Size(kBox, kBox));
  icon.GetViewAccessibility().SetIsIgnored(true);
  const bool is_bitmap =
      !suggestion.icon.IsEmpty() && suggestion.icon.IsImage();
  if (!is_bitmap) {
    icon.SetImage(suggestion.icon.IsEmpty()
                      ? ui::ImageModel::FromVectorIcon(
                            FallbackIcon(suggestion), visual_style::kMutedText,
                            visual_style::kCommandBarResultIconSize)
                      : suggestion.icon);
    icon.SetImageSize(gfx::Size(visual_style::kCommandBarResultIconSize,
                                visual_style::kCommandBarResultIconSize));
    return;
  }
  icon.SetImage(suggestion.icon);
  if (IsEngineSearch(suggestion)) {
    icon.SetImageSize(gfx::Size(visual_style::kCommandBarEngineIconSize,
                                visual_style::kCommandBarEngineIconSize));
    icon.SetBackground(
        CreateCommandBarSurface(CommandBarColor::kIconDisc, kBox / 2.0f));
    return;
  }
  icon.SetImageSize(gfx::Size(kBox, kBox));
  // Clip the favicon itself to the spec corners.
  icon.SetPaintToLayer();
  icon.layer()->SetFillsBoundsOpaquely(false);
  icon.layer()->SetRoundedCornerRadius(
      gfx::RoundedCornersF(visual_style::kCommandBarFaviconCornerRadius));
  icon.layer()->SetIsFastRoundedCorner(true);
}

}  // namespace

bool HasOnlyTabTraversalModifiers(const ui::KeyEvent& event) {
  return event.key_code() == ui::VKEY_TAB && !event.IsControlDown() &&
         !event.IsAltDown() && !event.IsCommandDown() && !event.IsAltGrDown();
}

int GetCommandBarRowHeight(const CommandBarSuggestion& suggestion) {
  switch (suggestion.kind) {
    case CommandBarSuggestionKind::kWebNavigation:
    case CommandBarSuggestionKind::kWebGuessedSite:
    case CommandBarSuggestionKind::kCalculatorResult:
    case CommandBarSuggestionKind::kNewDocument:
    case CommandBarSuggestionKind::kBang:
      return visual_style::kCommandBarResultRowHeight;
    case CommandBarSuggestionKind::kWebQuery:
      return visual_style::kCommandBarCompactRowHeight;
    case CommandBarSuggestionKind::kInputFallback:
    case CommandBarSuggestionKind::kForcedSearch:
    case CommandBarSuggestionKind::kSiteSearchProvider:
    case CommandBarSuggestionKind::kSiteSearch:
      return visual_style::kCommandBarVerbatimRowHeight;
    case CommandBarSuggestionKind::kLocalItem:
    case CommandBarSuggestionKind::kBookmark:
      return visual_style::kCommandBarLocalRowHeight;
  }
  return visual_style::kCommandBarLocalRowHeight;
}

CommandBarResultRow::CommandBarResultRow(const CommandBarSuggestion& suggestion,
                                         PressedCallback pressed_callback,
                                         PointerCallback pointer_callback,
                                         KeyCallback key_callback)
    : Button(std::move(pressed_callback)),
      pointer_callback_(std::move(pointer_callback)),
      key_callback_(std::move(key_callback)),
      is_active_tab_(suggestion.is_active_tab) {
  SetFocusBehavior(FocusBehavior::ALWAYS);
  SetHasInkDropActionOnClick(false);
  SetShowInkDropWhenHotTracked(false);
  SetPreferredSize(gfx::Size(visual_style::kCommandBarContentWidth,
                             GetCommandBarRowHeight(suggestion)));
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::VH(0, visual_style::kCommandBarResultHorizontalInset),
      visual_style::kCommandBarResultTextSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  ConfigureRowIcon(*AddChildView(std::make_unique<views::ImageView>()),
                   suggestion);

  // Title 14 and second line 12 with no gap, so two lines fit 40.
  auto* text = AddChildView(std::make_unique<views::View>());
  text->SetLayoutManager(std::make_unique<views::BoxLayout>(
                             views::BoxLayout::Orientation::kVertical))
      ->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  title_color_ = TitleColor(suggestion);
  title_ = text->AddChildView(std::make_unique<CommandBarLabel>(
      suggestion.title, title_color_,
      visual_style::kCommandBarResultTitleFontSize,
      TitleWeight(suggestion.kind)));
  title_->SetMultiLine(false);
  if (!suggestion.subtitle.empty()) {
    text->AddChildView(std::make_unique<CommandBarLabel>(
        suggestion.subtitle, CommandBarColor::kMutedText,
        visual_style::kCommandBarResultSubtitleFontSize));
  }
  text->GetViewAccessibility().SetIsIgnored(true);
  layout->SetFlexForView(text, 1);

  // The search for the typed text names its engine in the accept colour
  // ("Mit Google suchen"); other rows name their kind quietly.
  const bool is_input_fallback =
      suggestion.kind == CommandBarSuggestionKind::kInputFallback ||
      suggestion.kind == CommandBarSuggestionKind::kForcedSearch;
  auto* secondary = AddChildView(std::make_unique<CommandBarLabel>(
      suggestion.secondary_text,
      is_input_fallback ? CommandBarColor::kAcceptText
                        : CommandBarColor::kMutedText,
      is_input_fallback ? visual_style::kCommandBarResultOriginFontSize
                        : visual_style::kCommandBarKindLabelFontSize));
  secondary->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  secondary->SetElideBehavior(gfx::ELIDE_MIDDLE);
  secondary->SetMaximumWidthSingleLine(
      visual_style::kCommandBarSecondaryTextMaximumWidth);
  secondary->SetVisible(!suggestion.secondary_text.empty());

  // Only the live active tab carries the marker; other rows reserve nothing.
  if (is_active_tab_) {
    auto* active_tab_indicator =
        AddChildView(std::make_unique<views::ImageView>());
    active_tab_indicator->SetPreferredSize(
        gfx::Size(visual_style::kCommandBarResultIconBoxSize,
                  visual_style::kCommandBarResultIconBoxSize));
    active_tab_indicator->SetImageSize(
        gfx::Size(visual_style::kCommandBarResultIconSize,
                  visual_style::kCommandBarResultIconSize));
    active_tab_indicator->SetImage(ui::ImageModel::FromVectorIcon(
        vector_icons::kCheckCircleFilledIcon, visual_style::kAccent,
        visual_style::kCommandBarResultIconSize));
    active_tab_indicator->GetViewAccessibility().SetIsIgnored(true);
  }

  // The ↵ keycap stays the last child but takes space only on the selected
  // row (UpdateAcceptHint).
  accept_hint_ = AddChildView(std::make_unique<CommandBarLabel>(
      std::u16string(), CommandBarColor::kAcceptText,
      visual_style::kCommandBarKeycapFontSize));
  accept_hint_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  accept_hint_->SetPreferredSize(
      gfx::Size(visual_style::kCommandBarAcceptHintWidth,
                visual_style::kCommandBarAcceptHintHeight));
  accept_hint_->SetVisible(false);

  // The row is the pointer target for its whole area: hit testing must not
  // stop at a title or icon, or the row would see the enter event but never
  // the moves over its children (OnMouseMoved goes to the deepest view).
  for (views::View* child : children()) {
    child->SetCanProcessEventsWithinSubtree(false);
  }

  GetViewAccessibility().SetRole(ax::mojom::Role::kListBoxOption);
  GetViewAccessibility().SetName(AccessibleRowName(suggestion));
  if (is_active_tab_) {
    GetViewAccessibility().SetDescription(
        l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_CURRENT_TAB));
  } else if (IsWebSuggestion(suggestion)) {
    GetViewAccessibility().SetDescription(
        l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_WEB_SUGGESTION));
  }
  UpdateBackground();
}

CommandBarResultRow::~CommandBarResultRow() = default;

void CommandBarResultRow::SetCommandBarSelected(bool selected) {
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  GetViewAccessibility().SetIsSelected(selected_);
  UpdateBackground();
}

bool CommandBarResultRow::SkipDefaultKeyEventProcessing(
    const ui::KeyEvent& event) {
  return HasOnlyTabTraversalModifiers(event) ||
         views::Button::SkipDefaultKeyEventProcessing(event);
}

bool CommandBarResultRow::OnKeyPressed(const ui::KeyEvent& event) {
  return key_callback_.Run(event) || views::Button::OnKeyPressed(event);
}

void CommandBarResultRow::OnMouseEntered(const ui::MouseEvent& event) {
  views::Button::OnMouseEntered(event);
  NotifyPointer(event);
}

void CommandBarResultRow::OnMouseMoved(const ui::MouseEvent& event) {
  views::Button::OnMouseMoved(event);
  NotifyPointer(event);
}

void CommandBarResultRow::OnFocus() {
  views::Button::OnFocus();
  pointer_callback_.Run(std::nullopt);
  UpdateBackground();
}

void CommandBarResultRow::OnBlur() {
  views::Button::OnBlur();
  UpdateBackground();
}

void CommandBarResultRow::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  UpdateBackground();
}

void CommandBarResultRow::NotifyPointer(const ui::MouseEvent& event) {
  gfx::Point screen_point = event.location();
  views::View::ConvertPointToScreen(this, &screen_point);
  pointer_callback_.Run(screen_point);
}

void CommandBarResultRow::UpdateBackground() {
  const bool selected_or_focused = selected_ || HasFocus();
  const bool hovered = GetState() == ButtonState::STATE_HOVERED;
  const bool pressed = GetState() == ButtonState::STATE_PRESSED;
  // Rows stay transparent unless they carry semantic or interaction state.
  // The selected row (the Enter target) always reads as selected: a blue
  // tint with an inset outline. Pointer hover alone only lifts a row that is
  // not the selection.
  std::optional<CommandBarColor> fill;
  std::optional<CommandBarColor> stroke;
  if (pressed || selected_or_focused) {
    fill = CommandBarColor::kSelectedFill;
    stroke = CommandBarColor::kSelectedBorder;
  } else if (hovered) {
    fill = CommandBarColor::kHover;
  } else if (is_active_tab_) {
    fill = CommandBarColor::kActiveTabSurface;
  }
  surface_fill_ = fill;
  surface_stroke_ = stroke;
  SetBackground(fill.has_value()
                    ? CreateCommandBarSurface(
                          fill, visual_style::kCommandBarResultCornerRadius,
                          stroke)
                    : nullptr);
  if (title_) {
    title_->SetCommandBarColor(selected_or_focused ? CommandBarColor::kText
                                                   : title_color_);
  }
  UpdateAcceptHint(selected_or_focused);
}

void CommandBarResultRow::UpdateAcceptHint(bool show) {
  if (!accept_hint_ || accept_hint_->GetVisible() == show) {
    return;
  }
  accept_hint_->SetText(show ? kAcceptKeycap : u"");
  accept_hint_->SetBackground(
      show ? CreateCommandBarSurface(
                 std::nullopt, visual_style::kCommandBarKeycapCornerRadius,
                 CommandBarColor::kKeycapBorder)
           : nullptr);
  accept_hint_->SetVisible(show);
}

BEGIN_METADATA(CommandBarResultRow)
END_METADATA

}  // namespace ahoi
