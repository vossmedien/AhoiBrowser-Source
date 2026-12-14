// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

constexpr int kFooterCellHeight = visual_style::kSidebarActionCellHeight;
// The split cell holds two ordinary-width halves side by side in one row.
constexpr int kFooterHalfWidth = visual_style::kSidebarActionCellWidth;

class PageFallbackIconView final : public views::View {
  METADATA_HEADER(PageFallbackIconView, views::View)

 public:
  PageFallbackIconView(bool active, bool new_tab)
      : active_(active), new_tab_(new_tab) {
    GetViewAccessibility().SetIsIgnored(true);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setColor(GetColorProvider()->GetColor(
        active_ ? visual_style::kText : visual_style::kMutedText));
    stroke.setStrokeWidth(1.5f);
    stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    if (new_tab_) {
      const gfx::Point center = GetLocalBounds().CenterPoint();
      canvas->DrawLine(gfx::PointF(center.x() - 4.0f, center.y()),
                       gfx::PointF(center.x() + 4.0f, center.y()), stroke);
      canvas->DrawLine(gfx::PointF(center.x(), center.y() - 4.0f),
                       gfx::PointF(center.x(), center.y() + 4.0f), stroke);
      return;
    }

    const gfx::Point center = GetLocalBounds().CenterPoint();
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(
            vector_icons::kGlobeIcon, 16,
            GetColorProvider()->GetColor(active_ ? visual_style::kText
                                                 : visual_style::kMutedText)),
        center.x() - 8, center.y() - 8);
  }

 private:
  const bool active_;
  const bool new_tab_;
};

class TabCloseIconView final : public views::View {
  METADATA_HEADER(TabCloseIconView, views::View)

 public:
  explicit TabCloseIconView(bool active) : active_(active) {
    GetViewAccessibility().SetIsIgnored(true);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    const gfx::Point center = GetLocalBounds().CenterPoint();
    cc::PaintFlags stroke;
    stroke.setAntiAlias(true);
    stroke.setColor(GetColorProvider()->GetColor(
        active_ ? visual_style::kText : visual_style::kMutedText));
    stroke.setStrokeWidth(1.5f);
    stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
    stroke.setStyle(cc::PaintFlags::kStroke_Style);
    canvas->DrawLine(gfx::PointF(center.x() - 4.0f, center.y() - 4.0f),
                     gfx::PointF(center.x() + 4.0f, center.y() + 4.0f), stroke);
    canvas->DrawLine(gfx::PointF(center.x() + 4.0f, center.y() - 4.0f),
                     gfx::PointF(center.x() - 4.0f, center.y() + 4.0f), stroke);
  }

 private:
  const bool active_;
};

BEGIN_METADATA(PageFallbackIconView)
END_METADATA

BEGIN_METADATA(TabCloseIconView)
END_METADATA

class WorkspaceDotButton final : public views::Button {
  METADATA_HEADER(WorkspaceDotButton, views::Button)

 public:
  WorkspaceDotButton(PressedCallback callback,
                     base::RepeatingCallback<void(bool)> preview_callback,
                     SkColor accent,
                     const std::u16string& workspace_name)
      : views::Button(std::move(callback)),
        preview_callback_(std::move(preview_callback)),
        accent_(accent) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(14, 22));
    SetAccessibleName(workspace_name);
    SetTooltipText(workspace_name);
  }

  WorkspaceDotButton(const WorkspaceDotButton&) = delete;
  WorkspaceDotButton& operator=(const WorkspaceDotButton&) = delete;
  ~WorkspaceDotButton() override = default;

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdatePreviewState();
  }

  void OnFocus() override {
    views::Button::OnFocus();
    UpdatePreviewState();
  }

  void OnBlur() override {
    views::Button::OnBlur();
    UpdatePreviewState();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::PointF center{GetLocalBounds().CenterPoint()};
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(GetColorProvider()->GetColor(visual_style::kMutedText));
    canvas->DrawCircle(center, 3.0f, fill);
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.0f);
    ring.setColor(visual_style::AdaptDefaultAccent(
        accent_, color_utils::IsDark(GetColorProvider()->GetColor(
                     visual_style::kChromeSurface))));
    canvas->DrawCircle(center, 4.0f, ring);
    views::Button::PaintButtonContents(canvas);
  }

 private:
  void UpdatePreviewState() {
    const bool should_preview = HasFocus() ||
                                GetState() == ButtonState::STATE_HOVERED ||
                                GetState() == ButtonState::STATE_PRESSED;
    if (should_preview == previewing_) {
      return;
    }
    previewing_ = should_preview;
    preview_callback_.Run(previewing_);
  }

  base::RepeatingCallback<void(bool)> preview_callback_;
  const SkColor accent_;
  bool previewing_ = false;
};

BEGIN_METADATA(WorkspaceDotButton)
END_METADATA

// Selector pill geometry; PreferredWidth() mirrors this BoxLayout.
constexpr int kSelectorInset = 8;
constexpr int kSelectorSpacing = 8;
constexpr int kSelectorBadgeSize = 22;
constexpr int kSelectorEditIconSize = 14;

class WorkspaceSelectorButton final : public views::Button {
  METADATA_HEADER(WorkspaceSelectorButton, views::Button)

 public:
  explicit WorkspaceSelectorButton(PressedCallback callback)
      : Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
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
    badge_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    badge_->SetPreferredSize(
        gfx::Size(kSelectorBadgeSize, kSelectorBadgeSize));
    badge_->SetEnabledColor(visual_style::kAccent);
    badge_->SetBackground(views::CreateRoundedRectBackground(
        visual_style::kRestingControlSurface, 5));
    badge_->GetViewAccessibility().SetIsIgnored(true);

    title_ = AddChildView(std::make_unique<views::Label>(u"Ahoi"));
    title_->SetSubpixelRenderingEnabled(false);
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetEnabledColor(visual_style::kText);
    title_->GetViewAccessibility().SetIsIgnored(true);
    layout->SetFlexForView(title_, 1);

    // The hover-only edit icon keeps its slot while hidden, so hovering
    // never re-elides the name.
    edit_icon_ = AddChildView(std::make_unique<views::ImageView>());
    edit_icon_->SetImageSize(
        gfx::Size(kSelectorEditIconSize, kSelectorEditIconSize));
    edit_icon_->SetCanProcessEventsWithinSubtree(false);
    edit_icon_->GetViewAccessibility().SetIsIgnored(true);

    dots_ = AddChildView(std::make_unique<views::View>());
    auto* dots_layout =
        dots_->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 1));
    dots_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    dots_->SetVisible(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kButton);
    UpdateBackground();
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
      edit_icon_->SetVisible(false);
    }
    SetWorkspace(name, std::u16string(), std::nullopt);
    UpdateBackground();
  }

  void SetWorkspace(const std::u16string& name,
                    const std::u16string& icon,
                    std::optional<uint32_t> accent_argb) {
    active_name_ = name;
    active_icon_ = icon;
    active_accent_argb_ = accent_argb;
    UpdateTooltip();
    if (preview_index_.has_value()) {
      return;
    }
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
      return;
    }
    badge_->SetText(
        icon.empty() ? name.substr(0, std::min<size_t>(1, name.size())) : icon);
    SkColor accent = accent_argb.value_or(visual_style::kDefaultAccent);
    if (const ui::ColorProvider* provider = GetColorProvider()) {
      accent = visual_style::AdaptDefaultAccent(
          accent, color_utils::IsDark(
                      provider->GetColor(visual_style::kChromeSurface)));
    }
    badge_->SetEnabledColor(accent);
    badge_->SetBackground(views::CreateRoundedRectBackground(
        visual_style::kRestingControlSurface, 5));
    SetAccessibleName(
        name + l10n_util::GetStringUTF16(IDS_AHOI_WORKSPACE_SWITCH_SUFFIX));
  }

  void SetIndicators(std::vector<WorkspaceSelectorIndicator> indicators,
                     base::RepeatingCallback<void(size_t)> activate_callback) {
    preview_index_.reset();
    indicators_ = std::move(indicators);
    dots_->RemoveAllChildViews();
    for (size_t index = 0; index < indicators_.size(); ++index) {
      const WorkspaceSelectorIndicator& indicator = indicators_[index];
      auto dot = std::make_unique<WorkspaceDotButton>(
          base::BindRepeating(
              [](base::RepeatingCallback<void(size_t)> callback, size_t index,
                 const ui::Event&) { callback.Run(index); },
              activate_callback, indicator.workspace_index),
          base::BindRepeating(&WorkspaceSelectorButton::SetPreviewVisible,
                              base::Unretained(this), index),
          indicator.accent_argb.value_or(visual_style::kDefaultAccent),
          indicator.name);
      dots_->AddChildView(std::move(dot));
    }
    dots_->SetVisible(show_indicators_ && !indicators_.empty());
    ApplyWorkspacePresentation(active_name_, active_icon_, active_accent_argb_);
    InvalidateLayout();
  }

  // Width that shows the active name in full; a hover preview of another
  // workspace never changes it, so the header cannot flip under the pointer.
  int PreferredWidth(bool with_indicators) const {
    int width = 2 * kSelectorInset + kSelectorBadgeSize +
                gfx::GetStringWidth(active_name_, title_->font_list()) +
                kSelectorSpacing;
    if (!private_badge_) {
      width += kSelectorSpacing + kSelectorEditIconSize;
    }
    if (with_indicators && !indicators_.empty()) {
      width += kSelectorSpacing + dots_->GetPreferredSize().width();
    }
    return width + 1;  // Subpixel text rounding.
  }

  void SetFit(bool show_indicators, bool name_elided) {
    show_indicators_ = show_indicators;
    dots_->SetVisible(show_indicators_ && !indicators_.empty());
    name_elided_ = name_elided;
    UpdateTooltip();
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateBackground();
  }

  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    // The default accent has a dark-theme partner; repaint the badge. A
    // hover preview reapplies the active workspace when it ends.
    if (!preview_index_.has_value()) {
      ApplyWorkspacePresentation(active_name_, active_icon_,
                                 active_accent_argb_);
    }
  }

 private:
  void SetPreviewVisible(size_t index, bool visible) {
    if (visible && index < indicators_.size()) {
      preview_index_ = index;
      const WorkspaceSelectorIndicator& indicator = indicators_[index];
      ApplyWorkspacePresentation(indicator.name, indicator.icon,
                                 indicator.accent_argb);
      return;
    }
    if (!visible && preview_index_ == index) {
      preview_index_.reset();
      ApplyWorkspacePresentation(active_name_, active_icon_,
                                 active_accent_argb_);
    }
  }

  // Only an elided name needs a tooltip; the accessible name always carries
  // the full name.
  void UpdateTooltip() {
    SetTooltipText(name_elided_ ? active_name_ : std::u16string());
  }

  void UpdateBackground() {
    const bool hovered = GetState() == ButtonState::STATE_HOVERED ||
                         GetState() == ButtonState::STATE_PRESSED;
    edit_icon_->SetImage(
        hovered && !private_badge_
            ? ui::ImageModel::FromVectorIcon(
                  kEditIcon, visual_style::kMutedText, kSelectorEditIconSize)
            : ui::ImageModel());
    SetBackground(views::CreateRoundedRectBackground(
        hovered ? visual_style::kRestingControlHoverSurface
                : visual_style::kRestingControlSurface,
        visual_style::kRowCornerRadius));
  }

  raw_ptr<views::Label> badge_ = nullptr;
  raw_ptr<views::ImageView> private_badge_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageView> edit_icon_ = nullptr;
  raw_ptr<views::View> dots_ = nullptr;
  bool show_indicators_ = true;
  bool name_elided_ = false;
  std::u16string active_name_ = u"Ahoi";
  std::u16string active_icon_ = u"A";
  std::optional<uint32_t> active_accent_argb_;
  std::vector<WorkspaceSelectorIndicator> indicators_;
  std::optional<size_t> preview_index_;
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
      bool draw_idle_shape = false,
      float hover_top_radius = visual_style::kControlCornerRadius,
      float hover_bottom_radius = visual_style::kControlCornerRadius,
      std::optional<ui::ColorId> idle_fill = std::nullopt,
      std::optional<ui::ColorId> hover_fill = std::nullopt)
      : views::Button(std::move(callback)),
        hover_top_radius_(hover_top_radius),
        hover_bottom_radius_(hover_bottom_radius),
        idle_fill_(idle_fill),
        hover_fill_(hover_fill) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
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
    if (draw_idle_shape) {
      SetBorder(views::CreateRoundedRectBorder(
          1, visual_style::kControlCornerRadius, visual_style::kDivider));
    }
  }

  SidebarActionButton(const SidebarActionButton&) = delete;
  SidebarActionButton& operator=(const SidebarActionButton&) = delete;
  ~SidebarActionButton() override = default;

  void Layout(PassKey) override {
    icon_->SetBoundsRect(GetLocalBounds());
    LayoutSuperclass<views::Button>(this);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkColor idle =
        idle_fill_ ? GetColorProvider()->GetColor(*idle_fill_)
                   : SK_ColorTRANSPARENT;
    const SkColor hovered = GetColorProvider()->GetColor(
        hover_fill_.value_or(visual_style::kHoverSurface));
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(gfx::Tween::ColorValueBetween(
        GetState() == STATE_PRESSED ? 1.0 : hover_animation().GetCurrentValue(),
        idle, hovered));

    const SkVector radii[4] = {
        {hover_top_radius_, hover_top_radius_},
        {hover_top_radius_, hover_top_radius_},
        {hover_bottom_radius_, hover_bottom_radius_},
        {hover_bottom_radius_, hover_bottom_radius_},
    };
    canvas->sk_canvas()->drawRRect(
        SkRRect::MakeRectRadii(gfx::RectToSkRect(GetLocalBounds()), radii),
        fill);
    views::Button::PaintButtonContents(canvas);
  }

 private:
  raw_ptr<views::ImageView> icon_ = nullptr;
  const float hover_top_radius_;
  const float hover_bottom_radius_;
  const std::optional<ui::ColorId> idle_fill_, hover_fill_;
};

BEGIN_METADATA(SidebarActionButton)
END_METADATA

// Two independently actionable halves side by side in one dock row.
// A narrow transparent gap separates their borderless filled shapes; each half
// retains its own focus, tooltip, accessible name and native button semantics.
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
        kFooterHalfWidth, kFooterCellHeight, 16,
        /*draw_idle_shape=*/false, visual_style::kControlCornerRadius,
        visual_style::kControlCornerRadius,
        visual_style::kRestingControlSurface,
        visual_style::kRestingControlHoverSurface));
    bottom_ = AddChildView(std::make_unique<SidebarActionButton>(
        std::move(bottom_callback), bottom_icon, std::move(bottom_name),
        kFooterHalfWidth, kFooterCellHeight, 16,
        /*draw_idle_shape=*/false, visual_style::kControlCornerRadius,
        visual_style::kControlCornerRadius,
        visual_style::kRestingControlSurface,
        visual_style::kRestingControlHoverSurface));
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

std::unique_ptr<views::View> CreatePageFallbackIconView(bool active,
                                                        bool new_tab) {
  return std::make_unique<PageFallbackIconView>(active, new_tab);
}

std::unique_ptr<views::View> CreateTabCloseIconView(bool active) {
  return std::make_unique<TabCloseIconView>(active);
}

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

int GetWorkspaceSelectorPreferredWidth(const views::Button* button,
                                       bool with_indicators) {
  const auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button);
  return selector ? selector->PreferredWidth(with_indicators) : 0;
}

void SetWorkspaceSelectorFit(views::Button* button,
                             bool show_indicators,
                             bool name_elided) {
  if (auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button)) {
    selector->SetFit(show_indicators, name_elided);
  }
}

void SetWorkspaceSelectorIndicators(
    views::Button* button,
    std::vector<WorkspaceSelectorIndicator> indicators,
    base::RepeatingCallback<void(size_t)> activate_callback) {
  if (auto* selector = views::AsViewClass<WorkspaceSelectorButton>(button)) {
    selector->SetIndicators(std::move(indicators),
                            std::move(activate_callback));
  }
}

std::unique_ptr<views::View> CreateSidebarActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name) {
  return std::make_unique<SidebarActionButton>(
      std::move(callback), icon, std::move(accessible_name),
      visual_style::kSidebarActionCellWidth, kFooterCellHeight,
      /*icon_size=*/17, /*draw_idle_shape=*/false,
      visual_style::kControlCornerRadius, visual_style::kControlCornerRadius,
      visual_style::kRestingControlSurface,
      visual_style::kRestingControlHoverSurface);
}

std::unique_ptr<views::View> CreateSidebarHeaderActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name) {
  return std::make_unique<SidebarActionButton>(
      std::move(callback), icon, std::move(accessible_name),
      /*preferred_width=*/visual_style::kSidebarHeaderActionSize,
      /*preferred_height=*/visual_style::kSidebarHeaderActionSize,
      /*icon_size=*/15,
      /*draw_idle_shape=*/false,
      /*hover_top_radius=*/visual_style::kControlCornerRadius,
      /*hover_bottom_radius=*/visual_style::kControlCornerRadius);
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
