// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/appearance/opaque_palette.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

constexpr int kFooterCellHeight = visual_style::kSidebarActionCellHeight;
// The split cell holds two ordinary-width halves side by side in one row.
constexpr int kFooterHalfWidth = visual_style::kSidebarActionCellWidth;

// Selector pill geometry; PreferredWidth() mirrors this BoxLayout.
constexpr int kSelectorInset = 8;
constexpr int kSelectorSpacing = 8;
constexpr int kSelectorBadgeSize = 22;
constexpr int kSelectorBadgeCornerRadius = 6;
constexpr int kChevronSize = 14;

class WorkspaceSelectorButton final : public views::Button {
  METADATA_HEADER(WorkspaceSelectorButton, views::Button)

 public:
  explicit WorkspaceSelectorButton(PressedCallback callback)
      : Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), visual_style::kRowCornerRadius);
    auto* ring = views::FocusRing::Get(this);
    ring->SetColorId(visual_style::kFocusRing);
    ring->SetHaloInset(2);
    // Restoring focus after a workspace change is not keyboard traversal.
    ring->SetHasFocusPredicate(base::BindRepeating([](const views::View* view) {
      const auto* manager = view->GetFocusManager();
      return view->HasFocus() && manager && manager->focus_change_reason() ==
          views::FocusManager::FocusChangeReason::kFocusTraversal;
    }));
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(0, visual_style::kSidebarActionCellHeight));
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::VH(6, kSelectorInset), kSelectorSpacing));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    badge_ = AddChildView(std::make_unique<views::Label>(u"A"));
    badge_->SetSubpixelRenderingEnabled(false);
    badge_->SetAutoColorReadabilityEnabled(false);
    badge_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    badge_->SetPreferredSize(gfx::Size(kSelectorBadgeSize, kSelectorBadgeSize));
    badge_->SetFontList(
        badge_->font_list().DeriveWithWeight(gfx::Font::Weight::BOLD));
    badge_->GetViewAccessibility().SetIsIgnored(true);

    title_ = AddChildView(std::make_unique<views::Label>(u"Ahoi"));
    title_->SetFontList(title_->font_list().DeriveWithSizeDelta(3)
                            .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    title_->SetSubpixelRenderingEnabled(false);
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetEnabledColor(visual_style::kText);
    title_->GetViewAccessibility().SetIsIgnored(true);
    layout->SetFlexForView(title_, 1);

    // The chevron keeps its slot while the name elides.
    disclosure_ = AddChildView(std::make_unique<views::ImageView>());
    disclosure_->SetImageSize(
        gfx::Size(kChevronSize, kChevronSize));
    disclosure_->SetCanProcessEventsWithinSubtree(false);
    disclosure_->GetViewAccessibility().SetIsIgnored(true);

    GetViewAccessibility().SetRole(ax::mojom::Role::kButton);
    SetBackground(std::make_unique<SelectorBackground>());
    ApplyWorkspacePresentation(active_name_, active_icon_, active_accent_argb_);
  }

  WorkspaceSelectorButton(const WorkspaceSelectorButton&) = delete;
  WorkspaceSelectorButton& operator=(const WorkspaceSelectorButton&) = delete;
  ~WorkspaceSelectorButton() override = default;

  void SetPrivatePresentation(const std::u16string& name) {
    if (!private_badge_) {
      private_badge_ = AddChildViewAt(std::make_unique<views::ImageView>(), 0);
      private_badge_->SetImageSize(gfx::Size(16, 16));
      private_badge_->SetPreferredSize(
          gfx::Size(kSelectorBadgeSize, kSelectorBadgeSize));
      private_badge_->GetViewAccessibility().SetIsIgnored(true);
      badge_->SetVisible(false);
      disclosure_->SetVisible(false);
    }
    SetWorkspace(name, std::u16string(), std::nullopt);
  }

  void SetWorkspace(const std::u16string& name,
                    const std::u16string& icon,
                    std::optional<uint32_t> accent_argb) {
    active_name_ = name;
    active_icon_ = icon;
    active_accent_argb_ = accent_argb;
    UpdateTooltip();
    ApplyWorkspacePresentation(name, icon, accent_argb);
  }

  void ApplyWorkspacePresentation(const std::u16string& name,
                                  const std::u16string& icon,
                                  std::optional<uint32_t> accent_argb) {
    title_->SetText(name);
    if (private_badge_) {
      private_badge_->SetImage(ui::ImageModel::FromVectorIcon(
          kIncognitoIcon, visual_style::kText, 16));
      SetAccessibleName(name);
      UpdateBackground();
      return;
    }
    badge_->SetText(
        icon.empty() ? name.substr(0, std::min<size_t>(1, name.size())) : icon);
    const appearance::SidebarWorkspaceAccentTokens tokens =
        ResolveTokens(accent_argb);
    badge_->SetEnabledColor(tokens.badge_foreground);
    badge_->SetBackground(appearance::CreateSidebarRoundedSurfaceBackground(
        tokens.badge_fill, SK_ColorTRANSPARENT, kSelectorBadgeCornerRadius));
    SetAccessibleName(
        name + l10n_util::GetStringUTF16(IDS_AHOI_WORKSPACE_SWITCH_SUFFIX));
    UpdateBackground();
  }

  // Width that shows the active name in full.
  int PreferredWidth() const {
    int width = 2 * kSelectorInset + kSelectorBadgeSize +
                gfx::GetStringWidth(active_name_, title_->font_list()) +
                kSelectorSpacing;
    if (!private_badge_) {
      width += kSelectorSpacing + kChevronSize;
    }
    return width + 1;  // Subpixel text rounding.
  }

  void SetFit(bool name_elided) {
    name_elided_ = name_elided;
    UpdateTooltip();
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateBackground();
  }

  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    ApplyWorkspacePresentation(active_name_, active_icon_, active_accent_argb_);
  }

 private:
  // Resolve the workspace palette at paint time for live contrast changes.
  class SelectorBackground final : public views::Background {
   public:
    void Paint(gfx::Canvas* canvas, views::View* view) const override {
      const auto* selector = views::AsViewClass<WorkspaceSelectorButton>(view);
      const ui::ColorProvider* const provider = view->GetColorProvider();
      if (!selector || !provider) {
        return;
      }
      const bool hovered = selector->GetState() == ButtonState::STATE_HOVERED ||
                           selector->GetState() == ButtonState::STATE_PRESSED;
      SkColor fill = provider->GetColor(
          hovered ? visual_style::kRestingControlHoverSurface
                  : visual_style::kRestingControlSurface);
      if (!selector->private_badge_) {
        const appearance::SidebarWorkspaceAccentTokens tokens =
            selector->ResolveTokens(selector->active_accent_argb_);
        const SkColor tinted =
            hovered ? tokens.selector_hover_fill : tokens.selector_fill;
        if (SkColorGetA(tinted) > 0u) {
          fill = hovered ? tinted : SK_ColorTRANSPARENT;
        }
      }
      const gfx::RectF bounds(view->GetLocalBounds());
      cc::PaintFlags fill_flags;
      fill_flags.setAntiAlias(true);
      fill_flags.setStyle(cc::PaintFlags::kFill_Style);
      fill_flags.setColor(fill);
      canvas->DrawRoundRect(bounds, visual_style::kRowCornerRadius, fill_flags);
    }

    void OnViewThemeChanged(views::View* view) override {
      view->SchedulePaint();
    }

    std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
      return gfx::RoundedCornersF(visual_style::kRowCornerRadius);
    }
  };

  appearance::SidebarWorkspaceAccentTokens ResolveTokens(
      std::optional<uint32_t> accent_argb) const {
    const SkColor accent = accent_argb.value_or(visual_style::kDefaultAccent);
    if (const ui::ColorProvider* const provider = GetColorProvider()) {
      return appearance::ResolveSidebarWorkspaceAccent(
          accent, provider->GetColor(visual_style::kChromeSurface),
          provider->GetColor(visual_style::kSelectedSurface),
          provider->GetColor(visual_style::kText),
          provider->GetColor(visual_style::kMutedText),
          appearance::GetSidebarHighContrastForView(this));
    }
    const appearance::OpaquePalette& fallback =
        appearance::GetOpaquePalette(/*dark=*/false);
    return appearance::ResolveSidebarWorkspaceAccent(
        accent, fallback.frame, fallback.selection, fallback.primary_text,
        fallback.secondary_text, /*high_contrast=*/false);
  }

  // The accessible name always carries the full name.
  void UpdateTooltip() {
    SetTooltipText(name_elided_ ? active_name_ : std::u16string());
  }

  void UpdateBackground() {
    const bool hovered = GetState() == ButtonState::STATE_HOVERED ||
                         GetState() == ButtonState::STATE_PRESSED;
    disclosure_->SetImage(
        private_badge_
            ? ui::ImageModel()
            : ui::ImageModel::FromVectorIcon(
                  vector_icons::kKeyboardArrowDownIcon,
                  hovered ? visual_style::kText : visual_style::kMutedText,
                  kChevronSize));
    SchedulePaint();
  }

  raw_ptr<views::Label> badge_ = nullptr;
  raw_ptr<views::ImageView> private_badge_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageView> disclosure_ = nullptr;
  bool name_elided_ = false;
  std::u16string active_name_ = u"Ahoi";
  std::u16string active_icon_ = u"A";
  std::optional<uint32_t> active_accent_argb_;
};

BEGIN_METADATA(WorkspaceSelectorButton)
END_METADATA

class SidebarActionButton final : public views::Button {
  METADATA_HEADER(SidebarActionButton, views::Button)

 public:
  SidebarActionButton(
      PressedCallback callback,
      const gfx::VectorIcon& icon,
      std::u16string accessible_name,
      int preferred_width = visual_style::kSidebarActionCellWidth,
      int preferred_height = visual_style::kSidebarActionCellHeight,
      int icon_size = 19,
      bool header = false)
      : views::Button(std::move(callback)), header_(header) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), visual_style::kControlCornerRadius);
    views::FocusRing::Get(this)->SetColorId(visual_style::kFocusRing);
    views::FocusRing::Get(this)->SetHaloInset(2);
    SetAnimateOnStateChange(true);
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(preferred_width, preferred_height));
    SetAccessibleName(accessible_name);
    SetTooltipText(accessible_name);
    icon_ = AddChildView(
        std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
            icon, visual_style::kMutedText, icon_size)));
    icon_->SetCanProcessEventsWithinSubtree(false);
    icon_->GetViewAccessibility().SetIsIgnored(true);
  }

  SidebarActionButton(const SidebarActionButton&) = delete;
  SidebarActionButton& operator=(const SidebarActionButton&) = delete;
  ~SidebarActionButton() override = default;

  void Layout(PassKey) override {
    // Also an overlay on the icon, such as the progress of downloads.
    for (views::View* child : children()) {
      if (!views::IsViewClass<views::FocusRing>(child)) {
        child->SetBoundsRect(GetLocalBounds());
      }
    }
    LayoutSuperclass<views::Button>(this);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkColor idle = header_ ? GetColorProvider()->GetColor(
        visual_style::kRestingControlSurface) : SK_ColorTRANSPARENT;
    const SkColor hovered = GetColorProvider()->GetColor(
        header_ ? visual_style::kRestingControlHoverSurface
                : visual_style::kHoverSurface);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(gfx::Tween::ColorValueBetween(
        GetState() == STATE_PRESSED ? 1.0 : hover_animation().GetCurrentValue(),
        idle, hovered));

    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()),
                          visual_style::kControlCornerRadius, fill);
    views::Button::PaintButtonContents(canvas);
  }

 private:
  raw_ptr<views::ImageView> icon_ = nullptr;
  const bool header_;
};

BEGIN_METADATA(SidebarActionButton)
END_METADATA

// Two independently actionable halves side by side in one dock row.
class SidebarSplitActionCell final : public views::View {
  METADATA_HEADER(SidebarSplitActionCell, views::View)

 public:
  SidebarSplitActionCell(views::Button::PressedCallback top_callback,
                         const gfx::VectorIcon& top_icon,
                         std::u16string top_name,
                         views::Button::PressedCallback bottom_callback,
                         const gfx::VectorIcon& bottom_icon,
                         std::u16string bottom_name) {
    SetPreferredSize(gfx::Size(
        2 * kFooterHalfWidth + visual_style::kSidebarSplitActionGap,
        kFooterCellHeight));
    SetBackground(nullptr);
    SetBorder(nullptr);
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    top_ = AddChildView(std::make_unique<SidebarActionButton>(
        std::move(top_callback), top_icon, std::move(top_name),
        kFooterHalfWidth, kFooterCellHeight, 16));
    bottom_ = AddChildView(std::make_unique<SidebarActionButton>(
        std::move(bottom_callback), bottom_icon, std::move(bottom_name),
        kFooterHalfWidth, kFooterCellHeight, 16));
  }

  SidebarSplitActionCell(const SidebarSplitActionCell&) = delete;
  SidebarSplitActionCell& operator=(const SidebarSplitActionCell&) = delete;
  ~SidebarSplitActionCell() override = default;

  void Layout(PassKey) override {
    const gfx::Rect contents = GetContentsBounds();
    const int available_width =
        std::max(0, contents.width() - visual_style::kSidebarSplitActionGap);
    const int top_width = (available_width + 1) / 2;
    top_->SetBounds(contents.x(), contents.y(), top_width, contents.height());
    bottom_->SetBounds(
        contents.x() + top_width + visual_style::kSidebarSplitActionGap,
        contents.y(), available_width - top_width, contents.height());
  }

 private:
  raw_ptr<SidebarActionButton> top_ = nullptr;
  raw_ptr<SidebarActionButton> bottom_ = nullptr;
};

BEGIN_METADATA(SidebarSplitActionCell)
END_METADATA

// A compact, self-painted swatch avoids the double-shape produced by putting a
// tiny colored glyph inside a conventional rounded LabelButton. The complete
// visual surface is the color choice and the selected ring remains legible in
// both light and dark themes.
class GroupColorSwatchButton final : public views::Button {
  METADATA_HEADER(GroupColorSwatchButton, views::Button)

 public:
  GroupColorSwatchButton(PressedCallback callback,
                         std::optional<uint32_t> color,
                         std::u16string accessible_name)
      : views::Button(std::move(callback)), color_(color) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(visual_style::kSidebarActionCellHeight,
                               visual_style::kSidebarActionCellHeight));
    SetAccessibleName(accessible_name);
    SetTooltipText(accessible_name);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    UpdateAccessibleCheckedState();
  }

  GroupColorSwatchButton(const GroupColorSwatchButton&) = delete;
  GroupColorSwatchButton& operator=(const GroupColorSwatchButton&) = delete;
  ~GroupColorSwatchButton() override = default;

  void SetSelected(bool selected) {
    if (selected_ == selected) {
      return;
    }
    selected_ = selected;
    UpdateAccessibleCheckedState();
    SchedulePaint();
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }

  void UpdateAccessibleCheckedState() override {
    GetViewAccessibility().SetCheckedState(
        selected_ ? ax::mojom::CheckedState::kTrue
                  : ax::mojom::CheckedState::kFalse);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF swatch(GetLocalBounds());
    swatch.Inset(gfx::InsetsF(3.0f));
    const float radius = 7.0f;
    const SkColor swatch_color =
        color_.has_value()
            ? static_cast<SkColor>(*color_)
            : GetColorProvider()->GetColor(visual_style::kRaisedSurface);

    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(swatch_color);
    canvas->DrawRoundRect(swatch, radius, fill);

    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(selected_ ? 2.0f : 1.0f);
    outline.setColor(GetColorProvider()->GetColor(
        selected_ ? visual_style::kAccent : visual_style::kDivider));
    gfx::RectF outline_bounds = swatch;
    outline_bounds.Inset(selected_ ? -1.0f : 0.5f);
    canvas->DrawRoundRect(outline_bounds, radius + (selected_ ? 1.0f : 0.0f),
                          outline);

    if (!color_.has_value()) {
      cc::PaintFlags slash = outline;
      slash.setStrokeWidth(1.5f);
      slash.setStrokeCap(cc::PaintFlags::kRound_Cap);
      slash.setColor(GetColorProvider()->GetColor(visual_style::kMutedText));
      canvas->DrawLine(gfx::PointF(swatch.x() + 7.0f, swatch.bottom() - 7.0f),
                       gfx::PointF(swatch.right() - 7.0f, swatch.y() + 7.0f),
                       slash);
    }

    if (GetState() == ButtonState::STATE_HOVERED ||
        GetState() == ButtonState::STATE_PRESSED) {
      cc::PaintFlags hover = outline;
      hover.setStrokeWidth(1.0f);
      hover.setColor(GetColorProvider()->GetColor(visual_style::kFocusRing));
      gfx::RectF hover_bounds(GetLocalBounds());
      hover_bounds.Inset(gfx::InsetsF(1.0f));
      canvas->DrawRoundRect(hover_bounds, radius + 2.0f, hover);
    }
  }

 private:
  const std::optional<uint32_t> color_;
  bool selected_ = false;
};

BEGIN_METADATA(GroupColorSwatchButton)
END_METADATA

}  // namespace

std::unique_ptr<views::Button> CreateWorkspaceSelectorButton(
    views::Button::PressedCallback callback) {
  return std::make_unique<WorkspaceSelectorButton>(std::move(callback));
}

void SetWorkspaceSelectorPrivatePresentation(views::Button* button,
                                             const std::u16string& name) {
  if (auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button)) {
    selector->SetPrivatePresentation(name);
  }
}

void SetWorkspaceSelectorPresentation(views::Button* button,
                                      const std::u16string& name,
                                      const std::u16string& icon,
                                      std::optional<uint32_t> accent_argb) {
  if (auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button)) {
    selector->SetWorkspace(name, icon, accent_argb);
  }
}

int GetWorkspaceSelectorPreferredWidth(const views::Button* button) {
  const auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button);
  return selector ? selector->PreferredWidth() : 0;
}

void SetWorkspaceSelectorFit(views::Button* button, bool name_elided) {
  if (auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button)) {
    selector->SetFit(name_elided);
  }
}

std::unique_ptr<views::View> CreateSidebarActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name) {
  return std::make_unique<SidebarActionButton>(
      std::move(callback), icon, std::move(accessible_name),
      visual_style::kSidebarActionCellWidth, kFooterCellHeight,
      /*icon_size=*/17);
}

std::unique_ptr<views::View> CreateSidebarHeaderActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name) {
  return std::make_unique<SidebarActionButton>(
      std::move(callback), icon, std::move(accessible_name),
      /*preferred_width=*/visual_style::kSidebarHeaderActionSize,
      /*preferred_height=*/visual_style::kSidebarHeaderActionSize,
      /*icon_size=*/17, /*header=*/true);
}

void SetSidebarHeaderActionToggleState(views::View* button, bool checked) {
  auto* action = views::AsViewClass<SidebarActionButton>(button);
  if (!action) {
    return;
  }
  action->GetViewAccessibility().SetRole(ax::mojom::Role::kToggleButton);
  action->GetViewAccessibility().SetCheckedState(
      checked ? ax::mojom::CheckedState::kTrue
              : ax::mojom::CheckedState::kFalse);
}

std::unique_ptr<views::View> CreateSidebarSplitActionCell(
    views::Button::PressedCallback top_callback,
    const gfx::VectorIcon& top_icon,
    std::u16string top_name,
    views::Button::PressedCallback bottom_callback,
    const gfx::VectorIcon& bottom_icon,
    std::u16string bottom_name) {
  return std::make_unique<SidebarSplitActionCell>(
      std::move(top_callback), top_icon, std::move(top_name),
      std::move(bottom_callback), bottom_icon, std::move(bottom_name));
}

std::unique_ptr<views::Button> CreateGroupColorSwatchButton(
    views::Button::PressedCallback callback,
    std::optional<uint32_t> color,
    std::u16string accessible_name) {
  return std::make_unique<GroupColorSwatchButton>(std::move(callback), color,
                                                  std::move(accessible_name));
}

void SetGroupColorSwatchSelected(views::Button* button, bool selected) {
  if (auto* swatch = views::AsViewClass<GroupColorSwatchButton>(button)) {
    swatch->SetSelected(selected);
  }
}

}  // namespace ahoi::sidebar
