// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_workspace_dots_view.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/numerics/safe_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

// The strip stays one calm row: the active Workspace takes the accent and a
// larger radius, every other dot stays muted until hover or focus. Slots shrink
// with the Workspace count so a long switcher never overflows the narrowest
// sidebar. Ceiling: beyond roughly 33 Workspaces the strip keeps growing; a
// scrolling strip would be the upgrade path if that ever becomes real.
constexpr int kDotStripHeight = 20;
constexpr int kDotSlotMaximumWidth = 18;
constexpr int kDotSlotMinimumWidth = 4;
constexpr int kDotStripMaximumWidth = 132;
constexpr float kDotRadius = 3.0f;
constexpr float kEmphasizedDotRadius = 3.5f;
constexpr float kActiveDotRadius = 4.0f;
constexpr float kActivePillWidth = 14.0f;
constexpr float kActivePillHeight = 6.0f;
constexpr int kActivePillMinimumSlotWidth = 14;
// Radii follow the slot width, so compacted dots never overlap each other.
constexpr float kMinimumDotRadius = 1.5f;
// Arrow keys move focus inside this group (radio-button style), so Tab enters
// the strip once instead of once per Workspace.
constexpr int kDotFocusGroup = 7001;

class WorkspaceDotButton final : public views::Button {
  METADATA_HEADER(WorkspaceDotButton, views::Button)

 public:
  WorkspaceDotButton(SidebarWorkspaceDotsView* strip,
                     size_t index,
                     int set_size,
                     const SidebarWorkspaceDotItem& item,
                     int slot_width,
                     PressedCallback callback)
      : views::Button(std::move(callback)),
        strip_(strip),
        active_(item.active),
        accent_argb_(item.accent_argb) {
    // Dots scale with their slot: a compacted strip keeps dots inside their
    // own hit area instead of painting over the neighbour.
    const float scale =
        std::min(1.0f, static_cast<float>(slot_width) / kDotSlotMaximumWidth);
    dot_radius_ = std::max(kMinimumDotRadius, kDotRadius * scale);
    emphasized_radius_ =
        std::max(kMinimumDotRadius, kEmphasizedDotRadius * scale);
    active_radius_ = std::max(kMinimumDotRadius, kActiveDotRadius * scale);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(slot_width, kDotStripHeight));
    SetTooltipText(item.name);
    // "Workspace <Name>" keeps every dot distinguishable in the AX tree; the
    // active dot also reports the selected state and its position in the strip.
    GetViewAccessibility().SetName(u"Workspace " + item.name);
    GetViewAccessibility().SetPosInSet(base::checked_cast<int>(index) + 1);
    GetViewAccessibility().SetSetSize(set_size);
    GetViewAccessibility().SetIsSelected(active_);
    SetGroup(kDotFocusGroup);
    views::FocusRing::Install(this);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
  }

  WorkspaceDotButton(const WorkspaceDotButton&) = delete;
  WorkspaceDotButton& operator=(const WorkspaceDotButton&) = delete;
  ~WorkspaceDotButton() override = default;

  // views::View:
  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_RETURN) {
      // macOS does not map Return to a focused control's click.
      NotifyClick(event);
      return true;
    }
    if (event.key_code() == ui::VKEY_LEFT ||
        event.key_code() == ui::VKEY_RIGHT) {
      const bool forward =
          (event.key_code() == ui::VKEY_RIGHT) != base::i18n::IsRTL();
      return strip_ && strip_->FocusRelativeDot(forward ? 1 : -1);
    }
    return views::Button::OnKeyPressed(event);
  }

  // The dot itself grows slightly on hover and focus, so both states repaint.
  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  // Tab and Shift+Tab enter the strip once, on the active Workspace's dot.
  bool IsGroupFocusTraversable() const override { return false; }
  View* GetSelectedViewForGroup(int) override {
    return strip_ ? strip_->selected_dot() : nullptr;
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const ui::ColorProvider* const colors = GetColorProvider();
    if (!colors) {
      return;
    }
    const bool high_contrast = appearance::GetSidebarHighContrastForView(this);
    std::optional<appearance::SidebarWorkspaceAccentTokens> tokens;
    if (!high_contrast) {
      tokens = appearance::ResolveSidebarWorkspaceAccent(
          accent_argb_.value_or(visual_style::kDefaultAccent),
          colors->GetColor(visual_style::kChromeSurface),
          colors->GetColor(visual_style::kSelectedSurface),
          colors->GetColor(visual_style::kText),
          colors->GetColor(visual_style::kMutedText), /*high_contrast=*/false);
    }
    const ButtonState state = GetState();
    const bool emphasized = HasFocus() || state == ButtonState::STATE_HOVERED ||
                            state == ButtonState::STATE_PRESSED;
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    const gfx::PointF center(GetLocalBounds().CenterPoint());
    if (active_) {
      fill.setColor(high_contrast ? colors->GetColor(visual_style::kAccent)
                                  : tokens->dot_active);
      if (width() >= kActivePillMinimumSlotWidth) {
        const float pill_width =
            std::min(kActivePillWidth, static_cast<float>(width()) - 4.0f);
        const gfx::RectF pill(center.x() - pill_width / 2.0f,
                              center.y() - kActivePillHeight / 2.0f, pill_width,
                              kActivePillHeight);
        canvas->DrawRoundRect(pill, kActivePillHeight / 2.0f, fill);
      } else {
        canvas->DrawCircle(center, active_radius_, fill);
      }
    } else if (emphasized) {
      fill.setColor(high_contrast ? colors->GetColor(visual_style::kText)
                                  : tokens->dot_active);
      canvas->DrawCircle(center, emphasized_radius_, fill);
    } else {
      fill.setColor(high_contrast ? colors->GetColor(visual_style::kMutedText)
                                  : tokens->dot_inactive);
      canvas->DrawCircle(center, dot_radius_, fill);
    }
    views::Button::PaintButtonContents(canvas);
  }

 private:
  const raw_ptr<SidebarWorkspaceDotsView> strip_;
  const bool active_;
  const std::optional<uint32_t> accent_argb_;
  float dot_radius_ = kDotRadius;
  float emphasized_radius_ = kEmphasizedDotRadius;
  float active_radius_ = kActiveDotRadius;
};

BEGIN_METADATA(WorkspaceDotButton)
END_METADATA

}  // namespace

SidebarWorkspaceDotsView::SidebarWorkspaceDotsView(
    ItemsProvider items_provider,
    ActivateCallback activate_callback)
    : items_provider_(std::move(items_provider)),
      activate_callback_(std::move(activate_callback)) {
  SetBackground(nullptr);
  // The dots are the focus and AX targets; the strip only groups them.
  SetFocusBehavior(FocusBehavior::NEVER);
  GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
  GetViewAccessibility().SetName(u"Workspaces");
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      /*between_child_spacing=*/0));
  layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  // Populated by the host's existing refresh path; a single Workspace or none
  // keeps the strip hidden.
  SetVisible(false);
}

SidebarWorkspaceDotsView::~SidebarWorkspaceDotsView() = default;

void SidebarWorkspaceDotsView::Refresh() {
  std::vector<SidebarWorkspaceDotItem> items;
  if (items_provider_) {
    items = items_provider_.Run();
  }
  const bool changed = items != items_;
  items_ = std::move(items);
  if (changed) {
    RebuildDots();
  }
  // One Workspace needs no slider; the selector above already names it.
  SetVisible(items_.size() > 1);
}

SidebarWorkspaceDotsView* SidebarWorkspaceDotsView::FromHost(
    views::View& sidebar_host) {
  for (views::View* child : sidebar_host.children()) {
    if (auto* dots = views::AsViewClass<SidebarWorkspaceDotsView>(child)) {
      return dots;
    }
  }
  return nullptr;
}

void SidebarWorkspaceDotsView::RefreshInHost(views::View& sidebar_host) {
  if (auto* dots = FromHost(sidebar_host)) {
    dots->Refresh();
  }
}

bool SidebarWorkspaceDotsView::FocusRelativeDot(int delta) {
  if (dots_.empty() || delta == 0) {
    return false;
  }
  const views::FocusManager* const focus_manager = GetFocusManager();
  const views::View* const focused =
      focus_manager ? focus_manager->GetFocusedView() : nullptr;
  size_t index = active_index_;
  if (focused) {
    for (size_t candidate = 0; candidate < dots_.size(); ++candidate) {
      if (dots_[candidate] == focused) {
        index = candidate;
        break;
      }
    }
  }
  const int count = base::checked_cast<int>(dots_.size());
  const int next = ((base::checked_cast<int>(index) + delta) % count + count) %
                   count;
  dots_[static_cast<size_t>(next)]->RequestFocus();
  return true;
}

views::Button* SidebarWorkspaceDotsView::selected_dot() const {
  return active_index_ < dots_.size() ? dots_[active_index_].get() : nullptr;
}

views::Button* SidebarWorkspaceDotsView::dot_at_for_testing(
    size_t index) const {
  return index < dots_.size() ? dots_[index].get() : nullptr;
}

void SidebarWorkspaceDotsView::RebuildDots() {
  const bool restore_focus = ContainsFocusedDot();
  RemoveAllChildViews();
  dots_.clear();
  active_index_ = 0;
  if (!items_.empty()) {
    const int count = base::checked_cast<int>(items_.size());
    const int slot_width =
        std::clamp(kDotStripMaximumWidth / count, kDotSlotMinimumWidth,
                   kDotSlotMaximumWidth);
    for (size_t index = 0; index < items_.size(); ++index) {
      const SidebarWorkspaceDotItem& item = items_[index];
      if (item.active) {
        active_index_ = index;
      }
      dots_.push_back(AddChildView(std::make_unique<WorkspaceDotButton>(
          this, index, count, item, slot_width,
          base::BindRepeating(&SidebarWorkspaceDotsView::ScheduleActivate,
                              weak_ptr_factory_.GetWeakPtr(),
                              item.workspace_id))));
    }
  }
  InvalidateLayout();
  if (restore_focus && !dots_.empty()) {
    dots_[active_index_]->RequestFocus();
  }
}

bool SidebarWorkspaceDotsView::ContainsFocusedDot() const {
  const views::FocusManager* const focus_manager = GetFocusManager();
  const views::View* const focused =
      focus_manager ? focus_manager->GetFocusedView() : nullptr;
  return focused && Contains(focused);
}

void SidebarWorkspaceDotsView::ScheduleActivate(
    const base::Uuid& workspace_id) {
  if (!activate_callback_) {
    return;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](ActivateCallback activate, base::Uuid id) { activate.Run(id); },
          activate_callback_, workspace_id));
}

BEGIN_METADATA(SidebarWorkspaceDotsView)
END_METADATA

}  // namespace ahoi::sidebar
