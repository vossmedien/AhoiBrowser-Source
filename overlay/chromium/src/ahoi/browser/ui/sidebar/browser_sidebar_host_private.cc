// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_private.h"

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/empty_state/scene_cover.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_edge_reveal_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_workspace_header_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

enum PrivateSidebarMenuCommand {
  kPrivateFloating = 3,
  kPrivateHide,
};

}  // namespace

PrivateBrowserSidebarHostView::PrivateBrowserSidebarHostView(
    BrowserWindowInterface* browser)
    : browser_(browser) {
  CHECK(browser_ && browser_->GetProfile()->IsOffTheRecord());
  const bool german =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  const auto weak = weak_ptr_factory_.GetWeakPtr();
  SetBackground(nullptr);
  GetViewAccessibility().SetRole(ax::mojom::Role::kGenericContainer);
  GetViewAccessibility().SetName(german ? u"AhoiBrowser Inkognito"
                                        : u"AhoiBrowser Incognito");
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::TLBR(visual_style::kSidebarTopInset,
                        visual_style::kSidebarHorizontalInset,
                        visual_style::kSidebarBottomInset,
                        visual_style::kSidebarHorizontalInset),
      visual_style::kSidebarSectionSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto header = std::make_unique<SidebarWorkspaceHeaderView>();
  selector_ =
      header->AddChildView(CreateWorkspaceSelectorButton(base::BindRepeating(
          &PrivateBrowserSidebarHostView::ShowMenu, weak, true)));
  SetWorkspaceSelectorPrivatePresentation(selector_,
                                          german ? u"Inkognito" : u"Incognito");
  selector_->GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kMenu);
  header->SetSelector(selector_, selector_);
  header->AddChildView(CreateSidebarHeaderActionButton(
      base::BindRepeating(&PrivateBrowserSidebarHostView::PostBrowserCommand,
                          weak, IDC_FOCUS_LOCATION),
      vector_icons::kSearchIcon,
      german ? u"Inkognito-Adress- und Suchpalette öffnen"
             : u"Open Incognito address and search palette"));
  floating_button_ = header->AddChildView(CreateSidebarHeaderActionButton(
      base::BindRepeating(
          &PrivateBrowserSidebarHostView::PostPresentationAction, weak, false),
      kDockToLeftIcon,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_FLOATING_SIDEBAR)));
  hide_button_ = header->AddChildView(CreateSidebarHeaderActionButton(
      base::BindRepeating(
          &PrivateBrowserSidebarHostView::PostPresentationAction, weak, true),
      kLeftPanelCloseFlippableIcon,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_HIDE_SIDEBAR)));
  header->MarkCollapsibleAction(floating_button_);
  header->MarkCollapsibleAction(hide_button_);
  sections_button_ = header->AddChildView(CreateSidebarHeaderActionButton(
      base::BindRepeating(&PrivateBrowserSidebarHostView::ShowMenu, weak,
                          false),
      kMoreVertIcon, german ? u"Sidebar-Optionen" : u"Sidebar options"));
  sections_button_->GetViewAccessibility().SetHasPopup(
      ax::mojom::HasPopup::kMenu);
  AddChildView(std::move(header));

  // Only presentation is shared. Do not query normal profile bookmarks,
  // favorite references, saved tabs, history or Ahoi services for private UI.
  auto body = CreateSidebarTabsSurfaceView();
  auto* body_layout = body->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kSidebarSectionSpacing));
  body_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  body->AddChildView(CreateSidebarSectionDivider(
      base::BindRepeating(&PrivateBrowserSidebarHostView::CloseAllTabs, weak),
      german ? u"Alle schließen" : u"Close all",
      german ? u"Offene Tabs" : u"Open tabs",
      german ? u"Alle privaten Tabs schließen" : u"Close all private tabs"));
  tab_container_ = body->AddChildView(std::make_unique<views::View>());
  tab_container_->SetLayoutManager(std::make_unique<views::FillLayout>());
  body_layout->SetFlexForView(tab_container_, 1, /*use_min_size=*/false);
  auto* body_view = AddChildView(std::move(body));
  layout->SetFlexForView(body_view, 1, /*use_min_size=*/false);

  auto actions = std::make_unique<views::View>();
  auto* actions_layout =
      actions->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(2, 0),
          visual_style::kSidebarFooterSpacing));
  actions_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  const auto command = [&](int id) {
    return base::BindRepeating(
        &PrivateBrowserSidebarHostView::PostBrowserCommand, weak, id);
  };
  auto* split = actions->AddChildView(CreateSidebarSplitActionCell(
      command(IDC_NEW_TAB), vector_icons::kAddWeight500CustomIcon,
      gfx::RemoveAccelerator(l10n_util::GetStringUTF16(IDS_NEW_TAB)),
      command(IDC_NEW_INCOGNITO_WINDOW), kIncognitoIcon,
      gfx::RemoveAccelerator(
          l10n_util::GetStringUTF16(IDS_NEW_INCOGNITO_WINDOW))));
  actions_layout->SetFlexForView(split, 2);
  const auto add_action = [&](int id, const gfx::VectorIcon& icon, int label) {
    auto* action = actions->AddChildView(CreateSidebarActionButton(
        command(id), icon,
        gfx::RemoveAccelerator(l10n_util::GetStringUTF16(label))));
    actions_layout->SetFlexForView(action, 1);
  };
  add_action(IDC_SHOW_DOWNLOADS, vector_icons::kDownloadIcon,
             IDS_DOWNLOAD_HISTORY_TITLE);
  add_action(IDC_SHOW_HISTORY, vector_icons::kHistoryIcon, IDS_HISTORY_MENU);
  add_action(IDC_OPTIONS, vector_icons::kSettingsChromeRefreshOldIcon,
             IDS_SETTINGS);
  AddChildView(std::move(actions));

  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  presentation_mode_ = GetPresentationMode(*prefs);
  visible_mode_ = GetVisibleModeBeforeHidden(*prefs);
  appearance_signals_ =
      std::make_unique<appearance::AppearanceRuntimeSignalSource>(
          prefs, base::BindRepeating(
                     [](base::WeakPtr<PrivateBrowserSidebarHostView> host,
                        const appearance::GlassPolicy&) {
                       if (host) {
                         host->RefreshAppearance();
                       }
                     },
                     weak));
  RefreshAppearance();
}

PrivateBrowserSidebarHostView::~PrivateBrowserSidebarHostView() = default;

void PrivateBrowserSidebarHostView::PostBrowserCommand(int command_id,
                                                       const ui::Event&) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&PrivateBrowserSidebarHostView::ExecuteBrowserCommand,
                     weak_ptr_factory_.GetWeakPtr(), command_id));
}

void PrivateBrowserSidebarHostView::ExecuteBrowserCommand(int command_id) {
  if (command_id == IDC_NEW_TAB) {
    chrome::NewTab(browser_, NewTabTypes::kNewTabCommand);
    return;
  }
  chrome::ExecuteCommand(browser_, command_id);
}

void PrivateBrowserSidebarHostView::CloseAllTabs(const ui::Event&) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<PrivateBrowserSidebarHostView> host) {
                       if (host) {
                         host->browser_->GetTabStripModel()->CloseAllTabs();
                       }
                     },
                     weak_ptr_factory_.GetWeakPtr()));
}

void PrivateBrowserSidebarHostView::PostPresentationAction(bool hide,
                                                           const ui::Event&) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<PrivateBrowserSidebarHostView> host, bool hide) {
            if (host) {
              if (hide) {
                host->ToggleSidebarVisibility();
              } else {
                host->ToggleFloatingSidebar();
              }
            }
          },
          weak_ptr_factory_.GetWeakPtr(), hide));
}

bool PrivateBrowserSidebarHostView::SetPresentationMode(
    SidebarPresentationMode mode) {
  const PrefService& prefs = *browser_->GetProfile()->GetPrefs();
  if (!prefs.FindPreference(kSidebarPresentationModePref) ||
      prefs.IsManagedPreference(kSidebarPresentationModePref)) {
    return false;
  }
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (!browser_view || !browser_view->SetAhoiSidebarPresentationMode(mode)) {
    return false;
  }
  if (mode == SidebarPresentationMode::kHidden &&
      presentation_mode_ != SidebarPresentationMode::kHidden) {
    visible_mode_ = presentation_mode_;
  } else if (mode != SidebarPresentationMode::kHidden) {
    visible_mode_ = mode;
  }
  presentation_mode_ = mode;
  SetSidebarHeaderActionToggleState(floating_button_,
                                    mode == SidebarPresentationMode::kFloating);
  PresentVisibilityAction();
  RefreshAppearance();
  return true;
}

void PrivateBrowserSidebarHostView::AddedToWidget() {
  views::View::AddedToWidget();
  // Like the regular host: the empty window's sail scene leaves the card
  // out where it lies over the content.
  empty_state::AddSceneCover(this);
  // Construction preceded the window: the edge hint learns the
  // reduced-motion preference now.
  RefreshAppearance();
}

void PrivateBrowserSidebarHostView::VisibilityChanged(
    views::View* starting_from,
    bool is_visible) {
  views::View::VisibilityChanged(starting_from, is_visible);
  if (is_visible) {
    PresentVisibilityAction();
  }
}

bool PrivateBrowserSidebarHostView::IsRevealedWhileHidden() const {
  // Construction precedes BrowserView's installation on the Browser.
  auto* const browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  return browser_view && browser_view->GetAhoiSidebarPresentationMode() ==
                             SidebarPresentationMode::kHidden;
}

std::u16string PrivateBrowserSidebarHostView::VisibilityActionName() const {
  if (!IsRevealedWhileHidden()) {
    return l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_HIDE_SIDEBAR);
  }
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de"
             ? u"Seitenleiste anheften"
             : u"Pin sidebar";
}

void PrivateBrowserSidebarHostView::PresentVisibilityAction() {
  auto* const action = views::AsViewClass<views::Button>(hide_button_);
  if (!action) {
    return;
  }
  const std::u16string name = VisibilityActionName();
  action->SetAccessibleName(name);
  action->SetTooltipText(name);
}

bool PrivateBrowserSidebarHostView::ToggleFloatingSidebar() {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (!browser_view) {
    return false;
  }
  const auto mode = browser_view->GetAhoiSidebarPresentationMode();
  return SetPresentationMode(mode == SidebarPresentationMode::kHidden
                                 ? visible_mode_
                             : mode == SidebarPresentationMode::kFloating
                                 ? SidebarPresentationMode::kDocked
                                 : SidebarPresentationMode::kFloating);
}

bool PrivateBrowserSidebarHostView::ToggleSidebarVisibility() {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  return browser_view &&
         SetPresentationMode(browser_view->GetAhoiSidebarPresentationMode() ==
                                     SidebarPresentationMode::kHidden
                                 ? visible_mode_
                                 : SidebarPresentationMode::kHidden);
}

bool PrivateBrowserSidebarHostView::RestoreSidebar() {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  return browser_view &&
         browser_view->GetAhoiSidebarPresentationMode() ==
             SidebarPresentationMode::kHidden &&
         SetPresentationMode(visible_mode_);
}

void PrivateBrowserSidebarHostView::RefreshAppearance() {
  if (!appearance_signals_) {
    return;
  }
  // Construction precedes BrowserView's installation on the Browser. Do not
  // resolve its window here; presentation starts from the same preference
  // read by the region and subsequent private actions change only this window.
  const auto mode = presentation_mode_;
  // Private windows have no Space: the edge hint takes the system accent.
  SetSidebarEdgeHintAppearance(this, std::nullopt,
                               appearance_signals_->policy().reduced_motion);
  const auto surface = appearance::ResolveHostedSurfaceAppearance(
      appearance::SurfaceRole::kSidebar,
      appearance::DefaultHostForRole(appearance::SurfaceRole::kSidebar,
                                     mode != SidebarPresentationMode::kDocked),
      appearance_signals_->policy(), appearance::IsNativeBackdropAvailable());
  appearance::ApplySurfaceAppearance(
      this, surface, appearance::SurfaceCornerOwnership::kCaller);
  layer()->SetFillsBoundsOpaquely(false);
  SetSidebarHeaderActionToggleState(floating_button_,
                                    mode == SidebarPresentationMode::kFloating);
}

void PrivateBrowserSidebarHostView::ShowMenu(bool from_selector,
                                             const ui::Event& event) {
  if (menu_runner_ && menu_runner_->IsRunning()) {
    return;
  }
  menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  menu_model_->AddCheckItem(
      kPrivateFloating,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_FLOATING_SIDEBAR));
  menu_model_->AddItem(kPrivateHide, VisibilityActionName());
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  const auto weak = weak_ptr_factory_.GetWeakPtr();
  ScopedSidebarMenu showing(this);
  views::View* anchor =
      from_selector ? selector_.get() : sections_button_.get();
  menu_runner_->RunMenuAt(
      GetWidget(), nullptr,
      gfx::Rect(anchor->GetBoundsInScreen().bottom_left(), gfx::Size()),
      views::MenuAnchorPosition::kTopLeft,
      event.IsKeyEvent() ? ui::mojom::MenuSourceType::kKeyboard
                         : ui::mojom::MenuSourceType::kMouse);
  if (!weak) {
    return;
  }
  menu_runner_.reset();
  menu_model_.reset();
}

bool PrivateBrowserSidebarHostView::IsCommandIdChecked(int command_id) const {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  return command_id == kPrivateFloating && browser_view &&
         browser_view->GetAhoiSidebarPresentationMode() ==
             SidebarPresentationMode::kFloating;
}

bool PrivateBrowserSidebarHostView::IsCommandIdEnabled(int command_id) const {
  const PrefService& prefs = *browser_->GetProfile()->GetPrefs();
  return prefs.FindPreference(kSidebarPresentationModePref) &&
         !prefs.IsManagedPreference(kSidebarPresentationModePref);
}

void PrivateBrowserSidebarHostView::ExecuteCommand(int command_id, int) {
  if (!IsCommandIdEnabled(command_id)) {
    return;
  }
  switch (command_id) {
    case kPrivateFloating:
      ToggleFloatingSidebar();
      break;
    case kPrivateHide:
      ToggleSidebarVisibility();
      break;
  }
}

BEGIN_METADATA(PrivateBrowserSidebarHostView)
END_METADATA

}  // namespace ahoi::sidebar
