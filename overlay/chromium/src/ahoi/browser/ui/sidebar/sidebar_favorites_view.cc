// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_favorites_view.h"

#include <algorithm>
#include <set>

#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/task/single_thread_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/path_effect.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/compositor.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

// The compact favorite cards follow the accepted native sidebar preview. Their
// geometry is local: bookmark-shelf rows and footer actions keep their own
// established metrics.
constexpr int kTileSize = 42;
constexpr int kTileGap = 8;
constexpr float kTileCornerRadius = 12.0f;
constexpr int kMaximumColumns = 6;

// A local 16dp power glyph; Chromium's component icon set has no power icon.
constexpr gfx::PathElement kPowerPath[] = {
    gfx::CANVAS_DIMENSIONS, 16, gfx::STROKE, 1.5f,
    gfx::MOVE_TO, 8, 2, gfx::LINE_TO, 8, 8,
    gfx::MOVE_TO, 4.4f, 4, gfx::CUBIC_TO, 3, 5, 2.25f, 6.4f, 2.25f, 8,
    gfx::CUBIC_TO, 2.25f, 11.2f, 4.8f, 13.75f, 8, 13.75f,
    gfx::CUBIC_TO, 11.2f, 13.75f, 13.75f, 11.2f, 13.75f, 8,
    gfx::CUBIC_TO, 13.75f, 6.4f, 13, 5, 11.6f, 4};
const gfx::VectorIconRep kPowerReps[] = {{kPowerPath}};
const gfx::VectorIcon kPowerIcon(kPowerReps, 1, "ahoi_quick_entry_power");

// Design "SidebarEmpty" (issue #50): the add tile always shows a 1dp dashed
// outline with 10dp corners and a muted 16dp plus. The outline derives from
// the muted text role, so light and dark chrome both get a visible, quiet
// edge (about #ffffff33 on the dark sidebar) without hard-coding white.
constexpr float kAddTileCornerRadius = 10.0f;
constexpr int kAddTileIconSize = 16;
constexpr SkAlpha kAddTileOutlineAlpha = 0x4D;
constexpr SkAlpha kAddTileDisabledOutlineAlpha = 0x26;

class DashedTileBorder final : public views::Border {
 public:
  void Paint(const views::View& view, gfx::Canvas* canvas) override {
    const ui::ColorProvider* colors = view.GetColorProvider();
    if (!colors) {
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.0f);
    flags.setColor(SkColorSetA(colors->GetColor(visual_style::kMutedText),
                               view.GetEnabled()
                                   ? kAddTileOutlineAlpha
                                   : kAddTileDisabledOutlineAlpha));
    constexpr float kDashIntervals[] = {3.0f, 3.0f};
    flags.setPathEffect(cc::PathEffect::MakeDash(kDashIntervals, 2, 0.0f));
    gfx::RectF outline(view.GetLocalBounds());
    outline.Inset(0.5f);
    canvas->DrawRoundRect(outline, kAddTileCornerRadius - 0.5f, flags);
  }
  gfx::Insets GetInsets() const override { return gfx::Insets(8); }
  gfx::Size GetMinimumSize() const override { return gfx::Size(16, 16); }
};

ui::ImageModel FavoriteIcon(const ui::ImageModel& icon) {
  return icon.IsEmpty()
             ? ui::ImageModel::FromVectorIcon(vector_icons::kGlobeIcon,
                                              visual_style::kMutedText, 16)
             : icon;
}

void UpdateFavoriteButton(views::ImageButton* button,
                          const ui::ImageModel& icon,
                          const std::u16string& name) {
  for (auto state : {views::Button::STATE_NORMAL, views::Button::STATE_HOVERED,
                     views::Button::STATE_PRESSED}) {
    button->SetImageModel(state, FavoriteIcon(icon));
  }
  button->SetAccessibleName(name);
  button->SetTooltipText(name);
}

class FavoriteButton final : public views::ImageButton {
  METADATA_HEADER(FavoriteButton, views::ImageButton)

 public:
  FavoriteButton(PressedCallback callback,
                 const ui::ImageModel& icon,
                 const std::u16string& name,
                 base::RepeatingClosure close = {})
      : views::ImageButton(base::BindRepeating(&FavoriteButton::OnPressed,
                                              base::Unretained(this))),
        activate_(std::move(callback)),
        close_(std::move(close)) {
    views::ConfigureVectorImageButton(this);
    // ConfigureVectorImageButton leaves Chromium's red placeholder ink color.
    views::InkDrop::Get(this)->SetBaseColor(visual_style::kMutedText);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), kTileCornerRadius);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetRequestFocusOnPress(true);
    SetPreferredSize(gfx::Size(kTileSize, kTileSize));
    views::FocusRing::Get(this)->SetColorId(visual_style::kFocusRing);
    // Keep the complete focus outline inside the scroll viewport.
    views::FocusRing::Get(this)->SetHaloInset(2);
    Update(icon, name, false, /*force_update=*/true);
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override;

  void Update(const ui::ImageModel& icon,
              const std::u16string& name,
              bool active,
              bool force_update = false) {
    if (!force_update && icon_ == icon && name_ == name && active_ == active) {
      return;
    }
    icon_ = icon;
    name_ = name;
    active_ = active;
    if (!active_) {
      close_armed_ = false;
    }
    UpdatePresentation();
  }

  // The add tile rests without a fill but always keeps its dashed outline,
  // so it reads as a slot without competing with real favorites. Hover,
  // focus and press add a translucent tint, never an opaque block.
  void SetQuiet(bool quiet) {
    quiet_ = quiet;
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(),
        quiet_ ? kAddTileCornerRadius
               : kTileCornerRadius);
    // The tile paints its own translucent hover/press tint; an additional
    // ink-drop highlight would stack into the dark block of issue #50.
    views::InkDrop::Get(this)->SetMode(
        quiet_ ? views::InkDropHost::InkDropMode::OFF
               : views::InkDropHost::InkDropMode::ON);
    if (quiet_) {
      SetBorder(std::make_unique<DashedTileBorder>());
    }
    UpdatePresentation();
  }

  void StateChanged(ButtonState old_state) override {
    views::ImageButton::StateChanged(old_state);
    if (quiet_) UpdatePresentation();
  }

  void DisarmClose() {
    if (close_armed_) {
      close_armed_ = false;
      UpdatePresentation();
    }
  }

  KeyClickAction GetKeyClickActionForEvent(const ui::KeyEvent& event) override {
    // macOS's default Button declines Return; favorites explicitly support it.
    if (event.key_code() == ui::VKEY_RETURN && !event.IsShiftDown() &&
        !event.IsControlDown() && !event.IsAltDown() &&
        !event.IsCommandDown()) {
      return KeyClickAction::kOnKeyPress;
    }
    return views::ImageButton::GetKeyClickActionForEvent(event);
  }

  void OnFocus() override {
    views::ImageButton::OnFocus();
    if (quiet_) UpdatePresentation();
    ScrollRectToVisible(GetLocalBounds());
  }

  void OnBlur() override {
    DisarmClose();
    views::ImageButton::OnBlur();
    if (quiet_) UpdatePresentation();
  }

 private:
  void OnPressed(const ui::Event& event) {
    if (active_ && close_) {
      // Later clicks of a double or triple click are not another explicit
      // activation.
      if (event.IsMouseEvent() && event.AsMouseEvent()->GetClickCount() > 1) {
        return;
      }
      if (close_armed_) {
        const base::RepeatingClosure close = close_;
        DisarmClose();
        close.Run();
        // The callback may synchronously destroy this button.
        return;
      }
      RequestFocus();
      close_armed_ = true;
      UpdatePresentation();
      return;
    }
    if (activate_) {
      activate_.Run(event);
    }
  }

  void UpdatePresentation() {
    const bool german =
        base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
    const auto name = close_armed_
                          ? name_ + (german ? u" schließen" : u" — Close")
                          : name_;
    UpdateFavoriteButton(
        this, close_armed_ ? ui::ImageModel::FromVectorIcon(
                                kPowerIcon, visual_style::kText, 16)
                          : icon_,
        name);
    GetViewAccessibility().SetDescription(
        active_ ? (german ? u"Aktiv" : u"Active") : u"");
    if (quiet_) {
      UpdateQuietPresentation();
      return;
    }
    SetBackground(active_
                      ? appearance::CreateSidebarActiveFavoriteBackground(
                            kTileCornerRadius)
                      : views::CreateRoundedRectBackground(
                            visual_style::kRestingControlSurface,
                            kTileCornerRadius));
    SetBorder(views::CreateEmptyBorder(gfx::Insets(8)));
  }

  void UpdateQuietPresentation() {
    const bool pressed = GetState() == STATE_PRESSED;
    const bool tinted = pressed || GetState() == STATE_HOVERED || HasFocus();
    SetBackground(tinted ? views::CreateRoundedRectBackground(
                               pressed
                                   ? visual_style::kRestingControlHoverSurface
                                   : visual_style::kRestingControlSurface,
                               kAddTileCornerRadius)
                         : nullptr);
  }

  PressedCallback activate_;
  const base::RepeatingClosure close_;
  ui::ImageModel icon_;
  std::u16string name_;
  bool active_ = false;
  bool close_armed_ = false;
  bool quiet_ = false;
};

bool FavoriteButton::OnKeyPressed(const ui::KeyEvent& event) {
  // Holding Return/Space is not another explicit close activation.
  if (active_ && close_ && event.is_repeat() &&
      (event.key_code() == ui::VKEY_RETURN ||
       event.key_code() == ui::VKEY_SPACE)) {
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE && close_armed_) {
    DisarmClose();
    return true;
  }
  // RootView deliberately leaves Shift+F10 to controls on macOS.
  if (HasFocus() && GetEnabledInViewsSubtree() &&
      event.key_code() == ui::VKEY_F10 && event.IsShiftDown() &&
      !event.IsControlDown() && !event.IsAltDown() && !event.IsCommandDown() &&
      context_menu_controller()) {
    ShowContextMenu(GetKeyboardContextMenuLocation(),
                    ui::mojom::MenuSourceType::kKeyboard);
    // The native menu may synchronously destroy this button.
    return true;
  }
  return views::ImageButton::OnKeyPressed(event);
}

BEGIN_METADATA(FavoriteButton)
END_METADATA

}  // namespace

bool IsSidebarFavoriteTarget(const tab_tree::TreeNode& node,
                             const base::Uuid& workspace_id) {
  return workspace_id.is_valid() && node.id.is_valid() &&
         node.workspace_id == workspace_id && !node.tombstone &&
         node.type == tab_tree::TreeNodeType::kSavedPage && !node.is_temporary;
}

SidebarFavoritesView::SidebarFavoritesView(
    SidebarTreeViewModel* model,
    tab_tree::TabTreeStore* store,
    ItemsCallback items,
    ActivateCallback activate,
    ActivateCallback close,
    MenuCallback menu,
    base::RepeatingClosure add_current,
    base::RepeatingCallback<bool()> can_add_current)
    : model_(model),
      store_(store),
      items_callback_(std::move(items)),
      activate_callback_(std::move(activate)),
      close_callback_(std::move(close)),
      menu_callback_(std::move(menu)),
      can_add_current_(std::move(can_add_current)) {
  GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
  const bool german =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  GetViewAccessibility().SetName(german ? u"Favoriten in diesem Space"
                                        : u"Favorites in this Space");
  SetLayoutManager(std::make_unique<views::FillLayout>());
  auto grid = std::make_unique<views::View>();
  items_ = grid.get();
  items_->SetLayoutManager(
      std::make_unique<views::DelegatingLayoutManager>(this));
  auto scroll = std::make_unique<views::ScrollView>();
  // Keep the bounded height-for-width size. The preferred-size layer path
  // would clamp the wrapping contents to the viewport and lose scroll range.
  scroll->SetBackgroundColor(std::nullopt);
  scroll->SetDrawOverflowIndicator(true);
  scroll->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll->SetVerticalScrollBarMode(
      views::ScrollView::ScrollBarMode::kHiddenButEnabled);
  // Large collections scroll vertically rather than displacing tabs/footer.
  scroll->ClipHeightTo(kTileSize, 3 * kTileSize + 2 * kTileGap);
  scroll->SetContents(std::move(grid));
  scroll->RegisterPostLayoutCallback(base::BindRepeating(
      &SidebarFavoritesView::OnScrollViewLayout, weak_ptr_factory_.GetWeakPtr()));
  scroll_ = AddChildView(std::move(scroll));
  auto add = std::make_unique<FavoriteButton>(
      base::BindRepeating(
          [](base::RepeatingClosure action, const ui::Event&) { action.Run(); },
          std::move(add_current)),
      ui::ImageModel::FromVectorIcon(vector_icons::kAddWeight500CustomIcon,
                                     visual_style::kMutedText,
                                     kAddTileIconSize),
      german ? u"Aktuelle Seite zu Favoriten in diesem Space hinzufügen"
             : u"Add current page to favorites in this Space");
  add->SetQuiet(true);
  // Without a current page the tile stays a visibly unavailable slot.
  add->SetImageModel(views::Button::STATE_DISABLED,
                     ui::ImageModel::FromVectorIcon(
                         vector_icons::kAddWeight500CustomIcon,
                         visual_style::kDisabledIcon, kAddTileIconSize));
  add_button_ = items_->AddChildView(std::move(add));
  model_->AddObserver(this);
  store_->AddObserver(this);
  Refresh();
}

SidebarFavoritesView::~SidebarFavoritesView() {
  model_->RemoveObserver(this);
  store_->RemoveObserver(this);
}

void SidebarFavoritesView::OnScrollViewLayout(views::ScrollView* scroll) {
  auto* focus_manager = GetFocusManager();
  if (!focus_manager || !items_->Contains(focus_manager->GetFocusedView())) {
    return;
  }
  if (scroll->contents()->layer()) {
    // Composited scroll bounds take effect after a successful frame, not layout.
    GetWidget()->GetCompositor()->RequestSuccessfulPresentationTimeForNextFrame(
        base::IgnoreArgs<const viz::FrameTimingDetails&>(
            base::BindOnce(&SidebarFavoritesView::RevealFocusedItem,
                           weak_ptr_factory_.GetWeakPtr())));
  } else {
    RevealFocusedItem();
  }
}

void SidebarFavoritesView::RevealFocusedItem() {
  // Focus may have moved or the grid may have changed while awaiting the frame.
  auto* focus_manager = GetFocusManager();
  auto* focused = focus_manager ? focus_manager->GetFocusedView() : nullptr;
  if (focused && items_->Contains(focused)) {
    focused->ScrollRectToVisible(focused->GetLocalBounds());
  }
}

gfx::Size SidebarFavoritesView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  // Parent height is available space, not a reason to expand a sparse grid.
  return views::View::CalculatePreferredSize(
      views::SizeBounds(available_size.width(), views::SizeBound()));
}

views::ProposedLayout SidebarFavoritesView::CalculateProposedLayout(
    const views::SizeBounds& size_bounds) const {
  const int width = std::max(
      0, size_bounds.width().value_or(visual_style::kSidebarContentWidth));
  const int gap = kTileGap;
  const int count = static_cast<int>(items_->children().size());
  const int columns = std::max(
      1, std::min({count, kMaximumColumns,
                   (width + gap) / (kTileSize + gap)}));
  const int rows = (count + columns - 1) / columns;
  views::ProposedLayout layout;
  layout.host_size = gfx::Size(width, size_bounds.height().value_or(std::max(
                                          0, rows * (kTileSize + gap) - gap)));
  int index = 0;
  for (views::View* child : items_->children()) {
    layout.child_layouts.emplace_back(
        child, true,
        gfx::Rect((index % columns) * (kTileSize + gap),
                  (index / columns) * (kTileSize + gap), kTileSize,
                  kTileSize));
    ++index;
  }
  return layout;
}

void SidebarFavoritesView::ScheduleRefresh() {
  if (refresh_scheduled_) {
    return;
  }
  refresh_scheduled_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SidebarFavoritesView::Refresh,
                                weak_ptr_factory_.GetWeakPtr()));
}

void SidebarFavoritesView::DisarmCloseAffordances() {
  for (const auto& [key, button] : buttons_) {
    static_cast<FavoriteButton*>(button.get())->DisarmClose();
  }
}

bool SidebarFavoritesView::FocusItem(const base::Uuid& workspace_id,
                                     const base::Uuid& node_id) {
  Refresh();
  const auto it = buttons_.find({workspace_id, node_id});
  if (it == buttons_.end() || !it->second->IsDrawn() || !GetWidget()) {
    return false;
  }
  GetWidget()->LayoutRootViewIfNecessary();
  auto* button = static_cast<FavoriteButton*>(it->second.get());
  button->DisarmClose();
  button->RequestFocus();
  button->ScrollRectToVisible(button->GetLocalBounds());
  return button->HasFocus();
}

void SidebarFavoritesView::OnTreeReset() {
  // Hide old-space labels immediately, before the new tree finishes loading.
  scroll_->SetVisible(false);
  ScheduleRefresh();
}
void SidebarFavoritesView::OnTabTreeChanged(const tab_tree::TabTreeChange&) {
  ScheduleRefresh();
}
void SidebarFavoritesView::OnRowsInserted(size_t, size_t) { ScheduleRefresh(); }
void SidebarFavoritesView::OnRowsRemoved(size_t, size_t) { ScheduleRefresh(); }
void SidebarFavoritesView::OnRowsChanged(size_t, size_t) { ScheduleRefresh(); }
void SidebarFavoritesView::OnThemeChanged() {
  views::View::OnThemeChanged();
  has_rendered_state_ = false;
}

void SidebarFavoritesView::Refresh() {
  refresh_scheduled_ = false;
  std::vector<Item> raw_items = items_callback_.Run();
  std::vector<Item> normalized;
  std::set<Key> desired;
  for (Item& item : raw_items) {
    const Key key{item.workspace_id, item.node_id};
    if (key.first.is_valid() && key.second.is_valid() &&
        desired.insert(key).second) {
      normalized.push_back(std::move(item));
    }
  }
  const bool can_add = can_add_current_.Run();
  const ThemeSignature theme{
      .workspace_accent = appearance::GetSidebarWorkspaceAccentForView(this),
      .high_contrast = appearance::GetSidebarHighContrastForView(this),
      .german = base::i18n::GetDefaultIcuLocale().language_subtag() == "de",
      .color_provider_key = reinterpret_cast<uintptr_t>(GetColorProvider())};
  if (has_rendered_state_ && scroll_->GetVisible() &&
      can_add == rendered_can_add_ && theme == rendered_theme_ &&
      normalized == rendered_items_) {
    return;
  }
  ++refresh_apply_count_;
  const bool theme_changed = !has_rendered_state_ || theme != rendered_theme_;
  bool layout_changed =
      !has_rendered_state_ || !scroll_->GetVisible() || theme_changed;
  add_button_->SetEnabled(can_add);
  size_t position = 0;
  for (const auto& item : normalized) {
    const Key key{item.workspace_id, item.node_id};
    auto found = buttons_.find(key);
    views::ImageButton* button;
    if (found == buttons_.end()) {
      auto created = std::make_unique<FavoriteButton>(
          base::BindRepeating([](ActivateCallback a, Key k, const ui::Event&) {
            a.Run(k.first, k.second);
          }, activate_callback_, key),
          item.icon, item.title,
          base::BindRepeating([](ActivateCallback a, Key k) {
            a.Run(k.first, k.second);
          }, close_callback_, key));
      created->set_context_menu_controller(this);
      created->GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kMenu);
      button = items_->AddChildView(std::move(created));
      buttons_.emplace(key, button);
      layout_changed = true;
    } else {
      button = found->second;
    }
    static_cast<FavoriteButton*>(button)->Update(item.icon, item.title,
                                                 item.active, theme_changed);
    if (items_->GetIndexOf(button) != position) {
      items_->ReorderChildView(button, position);
      layout_changed = true;
    }
    ++position;
  }
  for (auto it = buttons_.begin(); it != buttons_.end();) {
    if (desired.contains(it->first)) {
      ++it;
      continue;
    }
    if (it->second->HasFocus()) {
      if (add_button_->GetEnabled()) add_button_->RequestFocus();
      else if (GetFocusManager()) GetFocusManager()->AdvanceFocus(false);
    }
    items_->RemoveChildViewT(it->second.get());
    it = buttons_.erase(it);
    layout_changed = true;
  }
  const size_t add_position = items_->children().size() - 1;
  if (items_->GetIndexOf(add_button_) != add_position) {
    items_->ReorderChildView(add_button_, add_position);
    layout_changed = true;
  }
  rendered_items_ = std::move(normalized);
  rendered_can_add_ = can_add;
  rendered_theme_ = theme;
  has_rendered_state_ = true;
  scroll_->SetVisible(true);
  if (layout_changed) {
    ++layout_invalidation_count_;
    scroll_->InvalidateLayout();
    PreferredSizeChanged();
  }
}
void SidebarFavoritesView::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  for (const auto& [key, button] : buttons_) {
    if (source == button) {
      // The native menu can synchronously destroy this window/view.
      const MenuCallback callback = menu_callback_;
      const Key target = key;
      callback.Run(target.first, target.second, point, source_type);
      return;
    }
  }
}
views::View* SidebarFavoritesView::item_at_for_testing(size_t index) const {
  return index < buttons_.size() ? items_->children()[index] : nullptr;
}
views::Button* SidebarFavoritesView::add_button_for_testing() const {
  return add_button_;
}
BEGIN_METADATA(SidebarFavoritesView)
END_METADATA
}  // namespace ahoi::sidebar
