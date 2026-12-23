// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/tab_tree/shared_settings_page.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {
namespace {

enum RemoteTabMenuCommand {
  kOpenHere = 1,
  kTakeOver,
  kFocusRemote,
  kDeleteRemoteTab,
};

bool UsesGermanUi() {
  return base::StartsWith(base::i18n::GetDefaultIcuLocale().tag_string(), "de",
                          base::CompareCase::INSENSITIVE_ASCII);
}

std::u16string Text(std::u16string_view german, std::u16string_view english) {
  return std::u16string(UsesGermanUi() ? german : english);
}

const gfx::VectorIcon& DeviceIcon(sync::DeviceType type) {
  switch (type) {
    case sync::DeviceType::kMacDesktop:
      return vector_icons::kDesktopWindowsIcon;
    case sync::DeviceType::kIPhone:
      return kSmartphoneRefreshOldIcon;
    case sync::DeviceType::kIPad:
      return kTabletFilledIcon;
    case sync::DeviceType::kOther:
      return vector_icons::kDevicesIcon;
  }
}

std::optional<tab_tree::SharedSettingsPage> SettingsPage(
    const RemoteTabRowModel& model) {
  return model.is_local_only_placeholder && model.tab.local_scheme == "chrome"
             ? tab_tree::SettingsPageForSharedTitle(
                   base::UTF8ToUTF16(model.tab.title))
             : std::nullopt;
}

std::u16string LocalOnlyTitle(const RemoteTabRowModel& model) {
  if (const auto settings = SettingsPage(model)) {
    switch (*settings) {
      case tab_tree::SharedSettingsPage::kHome:
        return Text(u"Einstellungen", u"Settings");
      case tab_tree::SharedSettingsPage::kAppearance:
        return Text(u"Einstellungen · Darstellung", u"Settings · Appearance");
      case tab_tree::SharedSettingsPage::kSearchEngine:
        return Text(u"Einstellungen · Suchmaschine",
                    u"Settings · Search engine");
      case tab_tree::SharedSettingsPage::kAhoi:
        return Text(u"Einstellungen · AhoiBrowser",
                    u"Settings · AhoiBrowser");
    }
  }
  const bool is_file = model.tab.local_scheme == "file";
  const std::u16string kind = is_file ? Text(u"Datei auf ", u"File on ")
                                      : Text(u"Interne Seite auf ",
                                             u"Internal page on ");
  switch (model.device_type) {
    case sync::DeviceType::kMacDesktop:
      return kind + Text(u"anderem Mac", u"another Mac");
    case sync::DeviceType::kIPhone:
      return kind + u"iPhone";
    case sync::DeviceType::kIPad:
      return kind + u"iPad";
    case sync::DeviceType::kOther:
      return kind + Text(u"anderem Gerät", u"another device");
  }
}

class RemoteTabRowView final : public views::Button,
                               public views::ContextMenuController,
                               public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(RemoteTabRowView, views::Button)

 public:
  RemoteTabRowView(RemoteTabRowModel model, RemoteTabRowActions actions)
      : views::Button(base::BindRepeating(&RemoteTabRowView::OnRowActivated,
                                          base::Unretained(this))),
        model_(std::move(model)),
        actions_(std::move(actions)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetNotifyEnterExitOnChild(true);

    favicon_ = AddChildView(std::make_unique<views::ImageView>());
    favicon_->SetImage(model_.is_local_only_placeholder
                            ? ui::ImageModel::FromVectorIcon(
                                  SettingsPage(model_)
                                      ? vector_icons::kSettingsIcon
                                      : vector_icons::kDescriptionIcon,
                                  visual_style::kMutedText, 16)
                            : std::move(model_.favicon));
    favicon_->SetImageSize(gfx::Size(16, 16));
    favicon_->SetCanProcessEventsWithinSubtree(false);
    favicon_->GetViewAccessibility().SetIsIgnored(true);

    fallback_ = AddChildView(CreatePageFallbackIconView(false, false));
    fallback_->SetVisible(!model_.is_local_only_placeholder &&
                          favicon_->GetImageModel().IsEmpty());
    fallback_->SetCanProcessEventsWithinSubtree(false);

    const std::u16string title = model_.is_local_only_placeholder
                                     ? LocalOnlyTitle(model_)
                                     : model_.tab.title.empty()
                                           ? base::UTF8ToUTF16(model_.tab.url)
                                           : base::UTF8ToUTF16(model_.tab.title);
    title_ = AddChildView(std::make_unique<views::Label>(title));
    title_->SetSubpixelRenderingEnabled(false);
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetEnabledColor(model_.is_local_only_placeholder &&
                                    !SettingsPage(model_)
                                ? visual_style::kMutedText
                                : visual_style::kText);
    title_->SetCanProcessEventsWithinSubtree(false);
    title_->GetViewAccessibility().SetIsIgnored(true);

    device_ = AddChildView(std::make_unique<views::ImageView>());
    device_->SetImage(ui::ImageModel::FromVectorIcon(
        DeviceIcon(model_.device_type),
        model_.selected_elsewhere ? visual_style::kAccent
                                  : visual_style::kMutedText,
        15));
    if (model_.selected_elsewhere) {
      SetBorder(CreateRemoteSelectionDot());
    }
    device_->SetImageSize(gfx::Size(15, 15));
    device_->SetCanProcessEventsWithinSubtree(false);
    device_->GetViewAccessibility().SetIsIgnored(true);

    std::u16string details = model_.device_name;
    if (!model_.workspace_name.empty()) {
      if (!details.empty()) {
        details += u" · ";
      }
      details += model_.workspace_name;
    }
    if (!model_.relative_activity.empty()) {
      if (!details.empty()) {
        details += u" · ";
      }
      details += model_.relative_activity;
    }
    if (!model_.remote_status.empty()) {
      if (!details.empty()) {
        details += u" · ";
      }
      details += model_.remote_status;
    }
    SetTooltipText(details);
    GetViewAccessibility().SetRole(model_.is_local_only_placeholder
                                       ? ax::mojom::Role::kButton
                                       : ax::mojom::Role::kTab);
    GetViewAccessibility().SetName(details.empty() ? title
                                                   : title + u" — " + details);
    if (!model_.is_local_only_placeholder) {
      set_context_menu_controller(this);
    }
    UpdateBackground();
  }

  RemoteTabRowView(const RemoteTabRowView&) = delete;
  RemoteTabRowView& operator=(const RemoteTabRowView&) = delete;
  ~RemoteTabRowView() override = default;

  const sync::RemoteTabRecord& tab() const { return model_.tab; }

  void SetSearchSelected(bool selected) {
    if (model_.is_local_only_placeholder) {
      return;
    }
    if (search_selected_ == selected) {
      return;
    }
    search_selected_ = selected;
    GetViewAccessibility().SetIsSelected(
        multi_active_ ? multi_selected_ : search_selected_);
    UpdateBackground();
  }

  void SetMultiSelected(bool active, bool selected) {
    if (model_.is_local_only_placeholder) {
      return;
    }
    if (multi_active_ == active && multi_selected_ == selected) {
      return;
    }
    multi_active_ = active;
    multi_selected_ = selected;
    device_->SetVisible(!multi_selected_);
    GetViewAccessibility().SetIsSelected(
        multi_active_ ? multi_selected_ : search_selected_);
    UpdateBackground();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0,
        appearance::GetSidebarDensityMetricsForView(this).row_height);
  }

  void Layout(PassKey) override {
    const auto density = appearance::GetSidebarDensityMetricsForView(this);
    const int icon_size =
        visual_style::kSidebarIconSize + density.icon_size_delta;
    appearance::ApplySidebarDensityFont(title_);
    const gfx::Rect icon_bounds(12, std::max(0, (height() - icon_size) / 2),
                                icon_size, icon_size);
    if (icon_size_ != icon_size) {
      icon_size_ = icon_size;
      UpdateBackground();
      favicon_->SetImageSize(gfx::Size(icon_size, icon_size));
      const int device_size = 15 + density.icon_size_delta;
      device_->SetImageSize(gfx::Size(device_size, device_size));
    }
    favicon_->SetBoundsRect(icon_bounds);
    fallback_->SetBoundsRect(icon_bounds);
    const SidebarTabTrailingLayout trailing = GetSidebarTabTrailingLayout(
        width(), height(), /*has_media_indicator=*/false,
        /*overlay_hover_action=*/false);
    const int device_size = 15 + density.icon_size_delta;
    device_->SetBounds(
        trailing.hover_action.x() +
            std::max(0, (trailing.hover_action.width() - device_size) / 2),
        std::max(0, (height() - device_size) / 2), device_size, device_size);
    gfx::Rect title_bounds = trailing.title;
    title_bounds.Inset(gfx::Insets::TLBR(0, density.icon_size_delta, 0, 0));
    title_->SetBoundsRect(title_bounds);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    views::Button::PaintButtonContents(canvas);
    if (multi_selected_ && GetColorProvider()) {
      const SidebarTabTrailingLayout trailing = GetSidebarTabTrailingLayout(
          width(), height(), /*has_media_indicator=*/false,
          /*overlay_hover_action=*/false);
      PaintSidebarMultiSelection(canvas, GetColorProvider(), GetLocalBounds(),
                                 trailing.hover_action);
    }
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (model_.is_local_only_placeholder) {
      return views::Button::OnKeyPressed(event);
    }
    if (event.key_code() == ui::VKEY_ESCAPE && multi_active_ &&
        actions_.clear_multi_selection) {
      actions_.clear_multi_selection.Run();
      return true;
    }
    if ((event.key_code() == ui::VKEY_BACK ||
         event.key_code() == ui::VKEY_DELETE) &&
        actions_.delete_tab) {
      actions_.delete_tab.Run(model_.tab);
      return true;
    }
    return views::Button::OnKeyPressed(event);
  }

  void StateChanged(ButtonState) override { UpdateBackground(); }

  void OnFocus() override {
    views::Button::OnFocus();
    UpdateBackground();
  }

  void OnBlur() override {
    views::Button::OnBlur();
    UpdateBackground();
  }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& screen_point,
      ui::mojom::MenuSourceType source_type) override {
    if (model_.is_local_only_placeholder || !GetWidget() || source != this ||
        menu_runner_) {
      return;
    }
    if (actions_.show_multi_select_menu &&
        actions_.show_multi_select_menu.Run(model_.tab, screen_point,
                                            source_type)) {
      return;
    }
    auto action_menu = std::make_unique<menus::ActionMenuModel>(this);
    menus::ActionMenuModel& action_menu_ref = *action_menu;
    menu_model_ = std::move(action_menu);
    // #110: one icon on every row, from the menus' one pipeline.
    const SkColor icon_color = GetColorProvider()->GetColor(ui::kColorMenuIcon);
    menu_model_->AddItemWithIcon(kOpenHere, Text(u"Hier öffnen", u"Open here"),
                                 menus::MenuIcon(kTabIcon, icon_color));
    if (model_.remote_actions_available && actions_.take_over) {
      menu_model_->AddItemWithIcon(kTakeOver,
                                   Text(u"In diesen Workspace übernehmen",
                                        u"Take over in this workspace"),
                                   menus::MenuIcon(kMoveGroupIcon, icon_color));
    }
    if (model_.remote_actions_available && actions_.focus_remote) {
      menu_model_->AddItemWithIcon(kFocusRemote,
                                   Text(u"Auf dem anderen Gerät fokussieren",
                                        u"Focus on the other device"),
                                   menus::MenuIcon(kDevicesIcon, icon_color));
    }
    if (actions_.delete_tab && model_.tab.tree_node_id.has_value()) {
      menu_model_->AddSeparator(ui::NORMAL_SEPARATOR);
      const SkColor destructive_color =
          GetColorProvider()->GetColor(visual_style::kErrorText);
      menu_model_->AddItemWithIcon(
          kDeleteRemoteTab,
          l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_MOVE_TO_TRASH),
          menus::MenuIcon(kDeleteIcon, destructive_color));
      action_menu_ref.SetDestructive(kDeleteRemoteTab);
    }
    menu_runner_ = std::make_unique<views::MenuRunner>(
        menu_model_.get(),
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
    const base::WeakPtr<RemoteTabRowView> alive =
        weak_ptr_factory_.GetWeakPtr();
    {
      // The context menu runs nested; the row is its anchor inside the host.
      const ScopedSidebarMenu showing(this);
      menu_runner_->RunMenuAt(GetWidget(), nullptr,
                              gfx::Rect(screen_point, gfx::Size()),
                              views::MenuAnchorPosition::kTopLeft, source_type);
    }
    if (!alive) {
      return;
    }
    menu_runner_.reset();
    menu_model_.reset();
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int command_id) const override {
    switch (command_id) {
      case kOpenHere:
        return !actions_.open_here.is_null();
      case kTakeOver:
        return model_.remote_actions_available && !actions_.take_over.is_null();
      case kFocusRemote:
        return model_.remote_actions_available &&
               !actions_.focus_remote.is_null();
      case kDeleteRemoteTab:
        return !actions_.delete_tab.is_null() &&
               model_.tab.tree_node_id.has_value();
      default:
        return false;
    }
  }

  void ExecuteCommand(int command_id, int event_flags) override {
    std::ignore = event_flags;
    switch (command_id) {
      case kOpenHere:
        actions_.open_here.Run(model_.tab);
        return;
      case kTakeOver:
        actions_.take_over.Run(model_.tab);
        return;
      case kFocusRemote:
        actions_.focus_remote.Run(model_.tab);
        return;
      case kDeleteRemoteTab:
        // Leave the native menu loop before deleting the node rebuilds rows.
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(actions_.delete_tab, model_.tab));
        return;
      default:
        return;
    }
  }

 private:
  void OnRowActivated(const ui::Event& event) {
    if (model_.is_local_only_placeholder) {
      if (actions_.activate_local_only) {
        actions_.activate_local_only.Run();
      }
      return;
    }
    if (event.IsMouseEvent()) {
      const ui::MouseEvent& mouse = *event.AsMouseEvent();
      if (actions_.select && actions_.select.Run(model_.tab, mouse)) {
        return;
      }
      if (mouse.IsCommandDown() || mouse.IsShiftDown()) {
        return;
      }
    }
    if (actions_.open_here) {
      actions_.open_here.Run(model_.tab);
    }
  }

  void UpdateBackground() {
    const std::optional<ui::ColorId> color =
        multi_selected_
            ? std::make_optional(visual_style::kDropTargetSurface)
        : (search_selected_ || HasFocus())
            ? std::make_optional(visual_style::kSelectedSurface)
        : (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED)
            ? std::make_optional(visual_style::kHoverSurface)
            : std::nullopt;
    SetBackground(
        color.has_value()
            ? views::CreateRoundedRectBackground(
                  *color, gfx::RoundedCornersF(visual_style::kSidebarTabCornerRadius),
                  gfx::Insets::VH(
                      appearance::GetSidebarDensityMetricsForView(this)
                          .row_vertical_inset,
                      visual_style::kSidebarTabRowHorizontalInset))
            : nullptr);
    SchedulePaint();
  }

  RemoteTabRowModel model_;
  RemoteTabRowActions actions_;
  raw_ptr<views::ImageView> favicon_ = nullptr;
  raw_ptr<views::View> fallback_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageView> device_ = nullptr;
  bool multi_active_ = false;
  bool multi_selected_ = false;
  bool search_selected_ = false;
  int icon_size_ = visual_style::kSidebarIconSize;
  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::WeakPtrFactory<RemoteTabRowView> weak_ptr_factory_{this};
};

BEGIN_METADATA(RemoteTabRowView)
END_METADATA

}  // namespace

RemoteTabRowActions::RemoteTabRowActions() = default;
RemoteTabRowActions::RemoteTabRowActions(const RemoteTabRowActions&) = default;
RemoteTabRowActions& RemoteTabRowActions::operator=(
    const RemoteTabRowActions&) = default;
RemoteTabRowActions::RemoteTabRowActions(RemoteTabRowActions&&) noexcept =
    default;
RemoteTabRowActions& RemoteTabRowActions::operator=(
    RemoteTabRowActions&&) noexcept = default;
RemoteTabRowActions::~RemoteTabRowActions() = default;

std::unique_ptr<views::View> CreateRemoteTabRowView(
    RemoteTabRowModel model,
    RemoteTabRowActions actions) {
  return std::make_unique<RemoteTabRowView>(std::move(model),
                                            std::move(actions));
}

std::optional<sync::RemoteTabRecord> GetRemoteTabForView(views::View* view) {
  auto* row = views::AsViewClass<RemoteTabRowView>(view);
  return row ? std::make_optional(row->tab()) : std::nullopt;
}

bool IsRemoteTemporaryRow(views::View* view) {
  return view && (GetRemoteTabForView(view).has_value() ||
                  std::ranges::any_of(view->children(), [](views::View* child) {
                    return GetRemoteTabForView(child).has_value();
                  }));
}

void SetRemoteTabSearchSelected(views::View* view, bool selected) {
  if (auto* row = views::AsViewClass<RemoteTabRowView>(view)) {
    row->SetSearchSelected(selected);
  }
}

void SetRemoteTabMultiSelected(views::View* view, bool active, bool selected) {
  if (auto* row = views::AsViewClass<RemoteTabRowView>(view)) {
    row->SetMultiSelected(active, selected);
  }
}

}  // namespace ahoi::sidebar
