// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_preview.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/client_view.h"

namespace ahoi {

namespace {

constexpr int kThumbnailAreaWidth =
    visual_style::kCommandBarPreviewWidth -
    2 * visual_style::kCommandBarPreviewInset;

std::unique_ptr<CommandBarLabel> CreateCardLabel(std::u16string text,
                                                int size,
                                                gfx::Font::Weight weight,
                                                CommandBarColor color) {
  return std::make_unique<CommandBarLabel>(std::move(text), color, size,
                                           weight);
}

// The 170-high area: the page's own thumbnail, aspect-fit, or the large icon
// with "Noch nicht geöffnet – kein Vorschaubild".
std::unique_ptr<views::View> CreateThumbnailArea(
    const CommandBarPreviewData& data) {
  auto area = std::make_unique<views::View>();
  area->SetPreferredSize(gfx::Size(
      kThumbnailAreaWidth, visual_style::kCommandBarPreviewThumbnailHeight));
  area->SetBackground(CreateCommandBarSurface(
      CommandBarColor::kInputFill,
      visual_style::kCommandBarPreviewThumbnailCornerRadius));
  if (data.live_view) {
    if (std::unique_ptr<views::View> live = data.live_view.Run()) {
      area->SetLayoutManager(std::make_unique<views::FillLayout>());
      area->AddChildView(std::move(live));
      return area;
    }
  }
  auto* layout = area->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kCommandBarPreviewSpacing));
  layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto* image = area->AddChildView(std::make_unique<views::ImageView>());
  image->GetViewAccessibility().SetIsIgnored(true);
  if (!data.thumbnail.isNull() && !data.thumbnail.size().IsEmpty()) {
    gfx::Size fitted = data.thumbnail.size();
    const float scale = std::min(
        static_cast<float>(kThumbnailAreaWidth) / fitted.width(),
        static_cast<float>(visual_style::kCommandBarPreviewThumbnailHeight) /
            fitted.height());
    fitted = gfx::ScaleToFlooredSize(fitted, scale);
    image->SetImage(ui::ImageModel::FromImageSkia(data.thumbnail));
    image->SetImageSize(fitted);
    return area;
  }
  image->SetImage(
      data.icon.IsEmpty()
          ? ui::ImageModel::FromVectorIcon(vector_icons::kGlobeIcon,
                                           visual_style::kMutedText,
                                           visual_style::kCommandBarPreviewIconSize)
          : data.icon);
  image->SetImageSize(gfx::Size(visual_style::kCommandBarPreviewIconSize,
                                visual_style::kCommandBarPreviewIconSize));
  if (!data.icon.IsEmpty() && data.icon.IsImage()) {
    // The large favicon gets the spec's 12 corners.
    image->SetPaintToLayer();
    image->layer()->SetFillsBoundsOpaquely(false);
    image->layer()->SetRoundedCornerRadius(
        gfx::RoundedCornersF(visual_style::kCommandBarPreviewIconCornerRadius));
    image->layer()->SetIsFastRoundedCorner(true);
  }
  if (data.awaiting_thumbnail) {
    return area;
  }
  area->AddChildView(CreateCardLabel(
      l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_PREVIEW_NO_THUMBNAIL),
      visual_style::kCommandBarResultOriginFontSize, gfx::Font::Weight::NORMAL,
      CommandBarColor::kMutedText));
  return area;
}

void FillCard(views::View& card, const CommandBarPreviewData& data) {
  card.RemoveAllChildViews();
  card.AddChildView(CreateThumbnailArea(data));
  auto* text = card.AddChildView(std::make_unique<views::View>());
  text->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kCommandBarPreviewTextSpacing));
  text->AddChildView(CreateCardLabel(
      data.title, visual_style::kCommandBarResultTitleFontSize,
      gfx::Font::Weight::SEMIBOLD, CommandBarColor::kText));
  if (!data.address.empty()) {
    text->AddChildView(CreateCardLabel(
        data.address, visual_style::kCommandBarResultOriginFontSize,
        gfx::Font::Weight::NORMAL, CommandBarColor::kAddress));
  }
  if (!data.detail.empty()) {
    text->AddChildView(CreateCardLabel(
        data.detail, visual_style::kCommandBarResultOriginFontSize,
        gfx::Font::Weight::NORMAL, CommandBarColor::kMutedText));
  }
  // A description of the selected option, like a tooltip: one node with the
  // whole text and never a focus stop of its own.
  card.GetViewAccessibility().SetRole(ax::mojom::Role::kTooltip);
  card.GetViewAccessibility().SetName(
      data.detail.empty()
          ? base::StrCat({data.title, u", ", data.address})
          : base::StrCat({data.title, u", ", data.address, u", ", data.detail}));
}

bool IsSameTarget(const CommandBarSuggestion& left,
                  const CommandBarSuggestion& right) {
  if (left.kind != right.kind) {
    return false;
  }
  if (left.item.has_value() && right.item.has_value()) {
    return left.item->type == right.item->type &&
           left.item->stable_id == right.item->stable_id;
  }
  return left.destination_url == right.destination_url &&
         left.title == right.title;
}

}  // namespace

CommandBarPreviewKind GetCommandBarPreviewKind(
    const CommandBarSuggestion& suggestion,
    bool has_live_tab) {
  switch (suggestion.kind) {
    case CommandBarSuggestionKind::kWebNavigation:
    case CommandBarSuggestionKind::kWebGuessedSite:
      return suggestion.destination_url.has_value()
                 ? CommandBarPreviewKind::kInfoCard
                 : CommandBarPreviewKind::kNone;
    case CommandBarSuggestionKind::kLocalItem:
      break;
    default:
      // Searches, engine queries, a typed address and website search.
      return CommandBarPreviewKind::kNone;
  }
  if (!suggestion.item.has_value() || !suggestion.destination_url.has_value()) {
    return CommandBarPreviewKind::kNone;
  }
  switch (suggestion.item->type) {
    case CommandItemType::kOpenTab:
      return has_live_tab ? CommandBarPreviewKind::kThumbnail
                          : CommandBarPreviewKind::kInfoCard;
    case CommandItemType::kSavedPage:
      return has_live_tab ? CommandBarPreviewKind::kThumbnail
                          : CommandBarPreviewKind::kInfoCard;
    case CommandItemType::kHistory:
      return CommandBarPreviewKind::kInfoCard;
    default:
      return CommandBarPreviewKind::kNone;
  }
}

std::optional<gfx::Rect> ComputeCommandBarPreviewBounds(
    const gfx::Rect& bar_in_screen,
    const gfx::Rect& row_in_screen,
    const gfx::Rect& work_area,
    const gfx::Size& card_size) {
  if (card_size.height() > work_area.height() ||
      card_size.width() > work_area.width()) {
    return std::nullopt;
  }
  const int gap = visual_style::kCommandBarPreviewGap;
  // Right of the bar, its top just above the selected row's.
  const int right_x = bar_in_screen.right() + gap;
  if (right_x + card_size.width() <= work_area.right()) {
    const int top = std::clamp(
        row_in_screen.y() - visual_style::kCommandBarPreviewRowOffset,
        work_area.y(), work_area.bottom() - card_size.height());
    return gfx::Rect(gfx::Point(right_x, top), card_size);
  }
  // Above the bar, left-aligned with it.
  const int above_y = bar_in_screen.y() - gap - card_size.height();
  if (above_y >= work_area.y()) {
    const int left = std::clamp(bar_in_screen.x(), work_area.x(),
                                work_area.right() - card_size.width());
    return gfx::Rect(gfx::Point(left, above_y), card_size);
  }
  return std::nullopt;
}

CommandBarPreview::CommandBarPreview(ResolveCallback resolve)
    : resolve_(std::move(resolve)) {}

CommandBarPreview::~CommandBarPreview() {
  show_timer_.Stop();
  weak_ptr_factory_.InvalidateWeakPtrs();
  card_ = nullptr;
  widget_.reset();
  delegate_.reset();
}

void CommandBarPreview::OnSelectionChanged(
    const CommandBarSuggestion* suggestion,
    views::View* row) {
  if (!suggestion || !row ||
      GetCommandBarPreviewKind(*suggestion, /*has_live_tab=*/true) ==
          CommandBarPreviewKind::kNone) {
    Hide();
    return;
  }
  const bool same_target = target_ && IsSameTarget(*target_, *suggestion);
  target_ = *suggestion;
  row_tracker_.SetView(row);
  if (widget_) {
    // Moving between previewable rows keeps the card and updates it at once.
    Refresh();
    return;
  }
  if (same_target && show_timer_.IsRunning()) {
    return;
  }
  show_timer_.Start(FROM_HERE, kOpenDelay,
                    base::BindOnce(&CommandBarPreview::Show,
                                   weak_ptr_factory_.GetWeakPtr()));
}

void CommandBarPreview::Refresh() {
  if (!target_ || show_timer_.IsRunning()) {
    return;
  }
  if (!row_tracker_.view()) {
    Hide();
    return;
  }
  const std::optional<CommandBarPreviewData> data = resolve_.Run(*target_);
  if (!data) {
    Hide();
    return;
  }
  UpdateCard(*data);
}

void CommandBarPreview::Hide() {
  target_.reset();
  row_tracker_.SetView(nullptr);
  show_timer_.Stop();
  CloseWidget();
}

void CommandBarPreview::Show() {
  Refresh();
}

void CommandBarPreview::UpdateCard(const CommandBarPreviewData& data) {
  views::View* const row = row_tracker_.view();
  views::Widget* const bar_widget = row ? row->GetWidget() : nullptr;
  if (!bar_widget) {
    Hide();
    return;
  }
  auto card = std::make_unique<views::View>();
  card->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets(visual_style::kCommandBarPreviewInset),
      visual_style::kCommandBarPreviewSpacing));
  // The same surface as the bar's panel (#232529 in dark appearance).
  card->SetBackground(
      CreateCommandBarSurface(CommandBarColor::kPanel,
                              visual_style::kCommandBarPreviewCornerRadius));
  FillCard(*card, data);
  const gfx::Size size(visual_style::kCommandBarPreviewWidth,
                       card->GetHeightForWidth(
                           visual_style::kCommandBarPreviewWidth));
  const views::View* const panel = bar_widget->client_view()
                                       ? bar_widget->client_view()
                                       : bar_widget->GetContentsView();
  const std::optional<gfx::Rect> bounds = ComputeCommandBarPreviewBounds(
      panel->GetBoundsInScreen(), row->GetBoundsInScreen(),
      bar_widget->GetWorkAreaBoundsInScreen(), size);
  if (!bounds) {
    CloseWidget();
    return;
  }

  if (widget_ && delegate_ && card_) {
    FillCard(*card_, data);
    card_->SetPreferredSize(size);
    delegate_->SetAccessibleTitle(data.title);
    delegate_->SetAnchorRect(*bounds);
    delegate_->SizeToContents();
    return;
  }

  card->SetPreferredSize(size);
  card->SetCanProcessEventsWithinSubtree(false);
  card_ = card.get();
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      /*anchor_view=*/nullptr, views::BubbleBorder::FLOAT,
      views::BubbleBorder::STANDARD_SHADOW, /*autosize=*/true);
  delegate->set_parent_window(bar_widget->GetNativeView());
  delegate->SetAnchorRect(*bounds);
  delegate->set_adjust_if_offscreen(false);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(data.title);
  delegate->SetAccessibleWindowRole(ax::mojom::Role::kTooltip);
  // The card paints its own surface; the bubble stays transparent behind it.
  delegate->SetBackgroundColor(SK_ColorTRANSPARENT);
  // Passive like the sidebar preview: no activation, no focus stop, no
  // pointer input, so focus stays in the command bar's input and clicks
  // reach the list.
  delegate->SetCanActivate(false);
  delegate->set_accept_events(false);
  delegate->set_focus_traversable_from_anchor_view(false);
  delegate->set_close_on_deactivate(false);
  delegate->set_margins(gfx::Insets());
  ConfigureCommandBarBubble(*delegate,
                            visual_style::kCommandBarPreviewCornerRadius,
                            visual_style::kCommandBarPreviewShadowElevation);
  delegate->SetContentsView(std::move(card));

  std::unique_ptr<views::Widget> widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.get());
  if (!widget) {
    card_ = nullptr;
    return;
  }
  delegate_ = std::move(delegate);
  widget_ = std::move(widget);
  widget_->MakeCloseSynchronous(base::IgnoreArgs<views::Widget::ClosedReason>(
      base::BindOnce(&CommandBarPreview::OnWidgetClosed,
                     weak_ptr_factory_.GetWeakPtr())));
  widget_->ShowInactive();
}

void CommandBarPreview::CloseWidget() {
  if (widget_) {
    widget_->Close();
  }
}

void CommandBarPreview::OnWidgetClosed() {
  card_ = nullptr;
  // The delegate must outlive the Widget (CLIENT_OWNS_WIDGET).
  widget_.reset();
  delegate_.reset();
}

}  // namespace ahoi
