// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_preview_controller.h"

#include <utility>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

constexpr base::TimeDelta kPreviewOpenDelay = base::Milliseconds(320);
constexpr int kCardActionIconSize = 18;
constexpr int kCardActionRowVerticalInset = 4;
constexpr int kCardActionRowHorizontalInset = 8;

const gfx::VectorIcon& CardActionIcon(SidebarTabCardAction action) {
  switch (action) {
    case SidebarTabCardAction::kPin:
      return kKeepIcon;
    case SidebarTabCardAction::kSplit:
      return kSplitSceneIcon;
    case SidebarTabCardAction::kEnterPictureInPicture:
    case SidebarTabCardAction::kExitPictureInPicture:
      break;
  }
  return vector_icons::kPictureInPictureAltIcon;
}

views::BubbleBorder::Arrow CardArrow(bool opens_left_of_row) {
  return opens_left_of_row ? views::BubbleBorder::RIGHT_CENTER
                           : views::BubbleBorder::LEFT_CENTER;
}

// The preview with its action row. It reports the pointer entering and
// leaving the whole card, buttons included, so the card can stay open while
// the pointer is on it.
class TabHoverCardView final : public views::View {
  METADATA_HEADER(TabHoverCardView, views::View)

 public:
  using HoverCallback = base::RepeatingCallback<void(bool)>;

  explicit TabHoverCardView(HoverCallback hover_callback)
      : hover_callback_(std::move(hover_callback)) {
    SetNotifyEnterExitOnChild(true);
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::View::OnMouseEntered(event);
    hover_callback_.Run(true);
  }

  void OnMouseExited(const ui::MouseEvent& event) override {
    views::View::OnMouseExited(event);
    hover_callback_.Run(false);
  }

 private:
  const HoverCallback hover_callback_;
};

BEGIN_METADATA(TabHoverCardView)
END_METADATA

}  // namespace

SidebarTabPreviewTarget SidebarTabPreviewTarget::SavedPage(base::Uuid node_id) {
  return {.kind = Kind::kSavedPage,
          .saved_node_id = std::move(node_id),
          .runtime_tab_handle = -1};
}

SidebarTabPreviewTarget SidebarTabPreviewTarget::RuntimeTab(int tab_handle) {
  return {.kind = Kind::kRuntimeTab,
          .saved_node_id = base::Uuid(),
          .runtime_tab_handle = tab_handle};
}

SidebarTabPreviewController::SidebarTabPreviewController(
    ResolveDataCallback resolve_data,
    ValidateAnchorCallback validate_anchor)
    : resolve_data_(std::move(resolve_data)),
      validate_anchor_(std::move(validate_anchor)) {}

SidebarTabPreviewController::~SidebarTabPreviewController() {
  show_timer_.Stop();
  hide_timer_.Stop();
  weak_ptr_factory_.InvalidateWeakPtrs();
  preview_image_view_ = nullptr;
  bubble_widget_.reset();
  bubble_delegate_.reset();
}

void SidebarTabPreviewController::SetActionCallback(
    RunActionCallback run_action) {
  run_action_ = std::move(run_action);
}

void SidebarTabPreviewController::SetInactiveCallback(
    base::RepeatingClosure inactive_callback) {
  inactive_callback_ = std::move(inactive_callback);
}

void SidebarTabPreviewController::OnSavedPageHover(const base::Uuid& node_id,
                                                   views::View* anchor,
                                                   bool hovered) {
  if (!node_id.is_valid()) {
    return;
  }
  Request(SidebarTabPreviewTarget::SavedPage(node_id), anchor, hovered);
}

void SidebarTabPreviewController::OnRuntimeTabHover(int tab_handle,
                                                    views::View* anchor,
                                                    bool hovered) {
  if (tab_handle < 0) {
    return;
  }
  Request(SidebarTabPreviewTarget::RuntimeTab(tab_handle), anchor, hovered);
}

void SidebarTabPreviewController::Refresh() {
  if (!target_.has_value()) {
    return;
  }
  if (!HasValidCurrentAnchor()) {
    // Rows are rebuilt whenever a tab changes. A card under the pointer names
    // its tab, not the row, so it stays as it is until the pointer leaves it
    // or its tab is gone.
    if (!card_hovered_ || !resolve_data_.Run(*target_).has_value()) {
      Hide();
    }
    return;
  }
  if (show_timer_.IsRunning()) {
    return;
  }
  std::optional<SidebarTabPreviewData> data = resolve_data_.Run(*target_);
  if (!data.has_value()) {
    Hide();
    return;
  }
  UpdateBubble(*data);
}

void SidebarTabPreviewController::Hide() {
  const bool was_active = IsActive();
  target_.reset();
  anchor_tracker_.SetView(nullptr);
  anchor_tracker_.SetIsDeletingCallback(base::OnceClosure());
  show_timer_.Stop();
  hide_timer_.Stop();
  CloseBubble();
  if (was_active && inactive_callback_) {
    inactive_callback_.Run();
  }
}

void SidebarTabPreviewController::Request(SidebarTabPreviewTarget target,
                                          views::View* anchor,
                                          bool hovered) {
  if (!hovered) {
    if (target_ == target) {
      HideUnlessCardIsReached();
    }
    return;
  }
  if (!anchor || !validate_anchor_.Run(target, anchor)) {
    return;
  }

  const bool same_target = target_ == target;
  target_ = std::move(target);
  anchor_tracker_.SetView(anchor);
  anchor_tracker_.SetIsDeletingCallback(
      base::BindOnce(&SidebarTabPreviewController::OnAnchorDeleting,
                     weak_ptr_factory_.GetWeakPtr()));
  show_timer_.Stop();
  hide_timer_.Stop();
  if (bubble_widget_) {
    if (!same_target && bubble_delegate_) {
      bubble_delegate_->SetAnchorView(anchor);
    }
    Refresh();
    return;
  }
  show_timer_.Start(FROM_HERE, kPreviewOpenDelay,
                    base::BindOnce(&SidebarTabPreviewController::ShowAfterDelay,
                                   weak_ptr_factory_.GetWeakPtr()));
}

void SidebarTabPreviewController::OnAnchorDeleting() {
  if (!card_hovered_) {
    Hide();
  }
}

bool SidebarTabPreviewController::HasValidCurrentAnchor() const {
  return target_.has_value() && anchor_tracker_.view() &&
         validate_anchor_.Run(*target_, anchor_tracker_.view());
}

void SidebarTabPreviewController::ShowAfterDelay() {
  if (!HasValidCurrentAnchor()) {
    Hide();
    return;
  }
  std::optional<SidebarTabPreviewData> data = resolve_data_.Run(*target_);
  if (!data.has_value()) {
    Hide();
    return;
  }
  UpdateBubble(*data);
}

void SidebarTabPreviewController::UpdateBubble(
    const SidebarTabPreviewData& data) {
  views::View* const anchor = anchor_tracker_.view();
  if (!HasValidCurrentAnchor()) {
    Hide();
    return;
  }
  const gfx::ImageSkia preview =
      CreateSidebarPreviewImage(anchor->GetWidget(), anchor->GetColorProvider(),
                                data.favicon, data.title, data.thumbnails);
  if (preview.isNull() || preview.size().IsEmpty()) {
    // Keep the hovered target so a later native thumbnail publication can
    // open the preview, but never display a placeholder or stale frame. A
    // pointer on the card has left the row, so nothing is hovered once the
    // card is gone and the preview must not come back on its own.
    if (card_hovered_) {
      Hide();
    } else {
      CloseBubble();
    }
    return;
  }

  const std::vector<SidebarTabCardButton> actions =
      run_action_ ? data.actions : std::vector<SidebarTabCardButton>();
  // The buttons belong to the bubble's fixed contents, so another set of
  // actions needs a new bubble. A card under the pointer keeps its buttons:
  // rebuilding it there would lose the pointer, and every action is checked
  // again when it runs.
  if (bubble_widget_ && actions != shown_actions_ && !card_hovered_) {
    CloseBubble();
  }

  if (bubble_widget_ && bubble_delegate_ && preview_image_view_) {
    bubble_delegate_->SetArrow(CardArrow(data.opens_left_of_row));
    bubble_delegate_->SetAnchorView(anchor);
    bubble_delegate_->SetAccessibleTitle(data.title);
    preview_image_view_->SetImage(ui::ImageModel::FromImageSkia(preview));
    preview_image_view_->SetImageSize(preview.size());
    preview_image_view_->SetPreferredSize(preview.size());
    preview_image_view_->InvalidateLayout();
    bubble_delegate_->SizeToContents();
    return;
  }

  auto image_view = std::make_unique<views::ImageView>();
  preview_image_view_ = image_view.get();
  preview_image_view_->SetImage(ui::ImageModel::FromImageSkia(preview));
  preview_image_view_->SetImageSize(preview.size());
  preview_image_view_->SetPreferredSize(preview.size());
  preview_image_view_->SetCanProcessEventsWithinSubtree(false);
  preview_image_view_->GetViewAccessibility().SetIsIgnored(true);

  std::unique_ptr<views::View> contents = std::move(image_view);
  if (!actions.empty()) {
    auto card = std::make_unique<TabHoverCardView>(
        base::BindRepeating(&SidebarTabPreviewController::OnCardHoverChanged,
                            weak_ptr_factory_.GetWeakPtr()));
    card->AddChildView(std::move(contents));
    auto* const row = card->AddChildView(std::make_unique<views::View>());
    row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::VH(kCardActionRowVerticalInset,
                        kCardActionRowHorizontalInset),
        visual_style::kSidebarHeaderActionSpacing));
    for (const SidebarTabCardButton& action : actions) {
      auto button = views::CreateVectorImageButtonWithNativeTheme(
          base::BindRepeating(&SidebarTabPreviewController::OnActionPressed,
                              weak_ptr_factory_.GetWeakPtr(), action.action),
          CardActionIcon(action.action), kCardActionIconSize,
          visual_style::kMutedText, visual_style::kDisabledIcon,
          visual_style::kText);
      button->SetAccessibleName(action.label);
      button->SetTooltipText(action.label);
      button->SetPreferredSize(
          gfx::Size(visual_style::kSidebarHeaderActionSize,
                    visual_style::kSidebarHeaderActionSize));
      row->AddChildView(std::move(button));
    }
    contents = std::move(card);
  }

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, CardArrow(data.opens_left_of_row),
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetAccessibleTitle(data.title);
  delegate->SetBackgroundColor(visual_style::kChromeSurface);
  delegate->SetCanActivate(false);
  // The preview deliberately overlaps the renderer. Without actions it must
  // remain completely transparent to pointer and keyboard input so the page
  // underneath retains normal hover, click and focus behavior. A card with
  // actions takes pointer input for its buttons, but still never activates.
  delegate->set_accept_events(!actions.empty());
  delegate->set_focus_traversable_from_anchor_view(false);
  delegate->set_close_on_deactivate(false);
  delegate->set_margins(gfx::Insets());
  delegate->SetContentsView(std::move(contents));

  std::unique_ptr<views::Widget> widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.get());
  if (!widget) {
    preview_image_view_ = nullptr;
    return;
  }
  bubble_delegate_ = std::move(delegate);
  bubble_widget_ = std::move(widget);
  shown_actions_ = actions;
  // Client-owned synchronous close removes the old widget from our state
  // before a rapid enter event for the next row can attempt to update it.
  // Without this, Close() may remain pending and swallow the next preview.
  bubble_widget_->MakeCloseSynchronous(
      base::IgnoreArgs<views::Widget::ClosedReason>(
          base::BindOnce(&SidebarTabPreviewController::OnBubbleClosed,
                         weak_ptr_factory_.GetWeakPtr())));
  // Fades in where nothing was showing. The next row's card replaces the last
  // one at once, so moving along the rows does not flicker.
  if (base::TimeTicks::Now() - last_closed_ < motion::kQuick) {
    bubble_widget_->ShowInactive();
    return;
  }
  fade_ = std::make_unique<views::WidgetFadeAnimator>(bubble_widget_.get());
  fade_->set_fade_in_duration(motion::kQuick);
  fade_->set_tween_type(motion::kEaseOut);
  fade_->set_show_type(
      views::WidgetFadeAnimator::WidgetShowType::kShowInactive);
  fade_->FadeIn();
}

void SidebarTabPreviewController::CloseBubble() {
  // A closing card no longer reports the pointer: an exit event delivered
  // during teardown must not hide the preview that replaces it.
  shown_actions_.clear();
  card_hovered_ = false;
  if (bubble_widget_) {
    bubble_widget_->Close();
  }
}

void SidebarTabPreviewController::OnBubbleClosed() {
  preview_image_view_ = nullptr;
  shown_actions_.clear();
  card_hovered_ = false;
  fade_.reset();
  last_closed_ = base::TimeTicks::Now();
  // The delegate must outlive the Widget. Reset in that exact order; this is
  // the close callback contract for CLIENT_OWNS_WIDGET.
  bubble_widget_.reset();
  bubble_delegate_.reset();
}

bool SidebarTabPreviewController::IsShowingActions() const {
  return bubble_widget_ && !shown_actions_.empty();
}

void SidebarTabPreviewController::HideUnlessCardIsReached() {
  if (!IsShowingActions()) {
    Hide();
    return;
  }
  // Same bridge as the folder's recent links: the pointer may cross from the
  // row to the card without the card closing under it.
  hide_timer_.Start(
      FROM_HERE, visual_style::kRecentLinksHoverCloseDelay,
      base::BindOnce(&SidebarTabPreviewController::HideIfCardIsNotHovered,
                     weak_ptr_factory_.GetWeakPtr()));
}

void SidebarTabPreviewController::HideIfCardIsNotHovered() {
  if (!card_hovered_) {
    Hide();
  }
}

void SidebarTabPreviewController::OnCardHoverChanged(bool hovered) {
  if (!IsShowingActions()) {
    return;
  }
  card_hovered_ = hovered;
  if (hovered) {
    hide_timer_.Stop();
    return;
  }
  // Back on its row the hover request stops this timer again.
  HideUnlessCardIsReached();
}

void SidebarTabPreviewController::OnActionPressed(SidebarTabCardAction action) {
  if (!target_.has_value()) {
    return;
  }
  // Leave the button's own event dispatch before the card that owns the
  // button closes.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SidebarTabPreviewController::RunAction,
                                weak_ptr_factory_.GetWeakPtr(), *target_,
                                action));
}

void SidebarTabPreviewController::RunAction(SidebarTabPreviewTarget target,
                                            SidebarTabCardAction action) {
  Hide();
  if (run_action_) {
    run_action_.Run(target, action);
  }
}

}  // namespace ahoi::sidebar
