// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_PREVIEW_CONTROLLER_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_PREVIEW_CONTROLLER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tab_card_actions.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/animation/widget_fade_animator.h"
#include "ui/views/view_tracker.h"

namespace views {
class BubbleDialogDelegate;
class ImageView;
class View;
class Widget;
}  // namespace views

namespace ahoi::sidebar {

struct SidebarTabPreviewTarget {
  enum class Kind {
    kSavedPage,
    kRuntimeTab,
  };

  static SidebarTabPreviewTarget SavedPage(base::Uuid node_id);
  static SidebarTabPreviewTarget RuntimeTab(int tab_handle);

  Kind kind = Kind::kRuntimeTab;
  base::Uuid saved_node_id;
  int runtime_tab_handle = -1;

  bool operator==(const SidebarTabPreviewTarget&) const = default;
};

// One button of the hover card. The label is its tooltip and accessible name.
struct SidebarTabCardButton {
  SidebarTabCardAction action = SidebarTabCardAction::kPin;
  std::u16string label;

  bool operator==(const SidebarTabCardButton&) const = default;
};

struct SidebarTabPreviewData {
  std::u16string title;
  gfx::ImageSkia favicon;
  std::vector<gfx::ImageSkia> thumbnails;
  // Empty for a plain preview, which stays transparent to the pointer.
  std::vector<SidebarTabCardButton> actions;
  // The sidebar sits at the right window edge, so the card opens to its left.
  bool opens_left_of_row = false;
};

// Owns the one hover surface for a browser sidebar: the passive tab preview,
// which becomes a hover card when the hovered tab offers actions. Stable
// target identity and anchor validation are intentionally centralized here
// because saved rows are virtualized and runtime rows may be rebuilt
// asynchronously.
class SidebarTabPreviewController final {
 public:
  using ResolveDataCallback =
      base::RepeatingCallback<std::optional<SidebarTabPreviewData>(
          const SidebarTabPreviewTarget&)>;
  using ValidateAnchorCallback =
      base::RepeatingCallback<bool(const SidebarTabPreviewTarget&,
                                   const views::View*)>;
  using RunActionCallback =
      base::RepeatingCallback<void(const SidebarTabPreviewTarget&,
                                   SidebarTabCardAction)>;

  SidebarTabPreviewController(ResolveDataCallback resolve_data,
                              ValidateAnchorCallback validate_anchor);
  SidebarTabPreviewController(const SidebarTabPreviewController&) = delete;
  SidebarTabPreviewController& operator=(const SidebarTabPreviewController&) =
      delete;
  ~SidebarTabPreviewController();

  // Without a callback every preview stays passive, whatever its data offers.
  void SetActionCallback(RunActionCallback run_action);
  void SetInactiveCallback(base::RepeatingClosure inactive_callback);
  bool IsActive() const {
    return target_.has_value() || bubble_widget_ != nullptr;
  }
  const std::optional<SidebarTabPreviewTarget>& active_target() const {
    return target_;
  }
  void OnSavedPageHover(const base::Uuid& node_id,
                        views::View* anchor,
                        bool hovered);
  void OnRuntimeTabHover(int tab_handle, views::View* anchor, bool hovered);
  void Refresh();
  void Hide();

 private:
  void Request(SidebarTabPreviewTarget target,
               views::View* anchor,
               bool hovered);
  // The row goes away; a card under the pointer outlives it.
  void OnAnchorDeleting();
  bool HasValidCurrentAnchor() const;
  void ShowAfterDelay();
  void UpdateBubble(const SidebarTabPreviewData& data);
  void CloseBubble();
  void OnBubbleClosed();
  bool IsShowingActions() const;
  // Keeps a card with actions open long enough to reach it from its row.
  void HideUnlessCardIsReached();
  void HideIfCardIsNotHovered();
  void OnCardHoverChanged(bool hovered);
  void OnActionPressed(SidebarTabCardAction action);
  void RunAction(SidebarTabPreviewTarget target, SidebarTabCardAction action);

  const ResolveDataCallback resolve_data_;
  const ValidateAnchorCallback validate_anchor_;
  std::optional<SidebarTabPreviewTarget> target_;
  views::ViewTracker anchor_tracker_;
  RunActionCallback run_action_;
  base::RepeatingClosure inactive_callback_;
  base::OneShotTimer show_timer_;
  base::OneShotTimer hide_timer_;
  // The buttons of the open bubble; empty for a plain preview.
  std::vector<SidebarTabCardButton> shown_actions_;
  bool card_hovered_ = false;
  raw_ptr<views::ImageView> preview_image_view_ = nullptr;
  std::unique_ptr<views::BubbleDialogDelegate> bubble_delegate_;
  std::unique_ptr<views::Widget> bubble_widget_;
  // Observes `bubble_widget_`; reset first.
  std::unique_ptr<views::WidgetFadeAnimator> fade_;
  base::TimeTicks last_closed_;
  base::WeakPtrFactory<SidebarTabPreviewController> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_PREVIEW_CONTROLLER_H_
