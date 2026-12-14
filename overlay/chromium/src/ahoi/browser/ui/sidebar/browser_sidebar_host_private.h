// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_PRIVATE_H_
#define AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_PRIVATE_H_

#include <memory>
#include <string>

#include "ahoi/browser/ui/appearance/appearance_runtime_signals.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_types.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

// Shared Ahoi chrome around Chromium's existing private TabStripView. This
// host has no SessionBridge, workspace/store, history or sync dependencies.
class PrivateBrowserSidebarHostView final
    : public views::View,
      public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(PrivateBrowserSidebarHostView, views::View)

 public:
  explicit PrivateBrowserSidebarHostView(BrowserWindowInterface* browser);
  ~PrivateBrowserSidebarHostView() override;

  views::View* tab_container() const { return tab_container_; }
  bool ToggleFloatingSidebar();
  bool ToggleSidebarVisibility();
  bool RestoreSidebar();
  void RefreshAppearance();

  // views::View:
  void AddedToWidget() override;
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;

 private:
  // A hidden sidebar is drawn only while revealed at the window edge, where
  // the visibility action pins it again (#106), so it is named that way.
  bool IsRevealedWhileHidden() const;
  std::u16string VisibilityActionName() const;
  void PresentVisibilityAction();
  void PostBrowserCommand(int command_id, const ui::Event& event);
  void ExecuteBrowserCommand(int command_id);
  void PostPresentationAction(bool hide, const ui::Event& event);
  bool SetPresentationMode(SidebarPresentationMode mode);
  void ShowMenu(bool from_selector, const ui::Event& event);
  void CloseAllTabs(const ui::Event& event);
  bool IsCommandIdChecked(int command_id) const override;
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

  const raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<views::View> tab_container_ = nullptr;
  raw_ptr<views::View> floating_button_ = nullptr;
  raw_ptr<views::View> hide_button_ = nullptr;
  raw_ptr<views::Button> selector_ = nullptr;
  raw_ptr<views::View> sections_button_ = nullptr;
  SidebarPresentationMode presentation_mode_ = SidebarPresentationMode::kDocked;
  SidebarPresentationMode visible_mode_ = SidebarPresentationMode::kDocked;
  std::unique_ptr<appearance::AppearanceRuntimeSignalSource>
      appearance_signals_;
  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::WeakPtrFactory<PrivateBrowserSidebarHostView> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_PRIVATE_H_
