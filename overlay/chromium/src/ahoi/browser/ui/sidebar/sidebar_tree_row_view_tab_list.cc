// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_tab_list_hooks.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "ui/events/event.h"
#include "ui/views/controls/progress_bar.h"

namespace ahoi::sidebar {

namespace {

bool RunCloseSavedPageTab(
    const base::RepeatingCallback<bool(const base::Uuid&)>& close,
    const base::Uuid& node_id) {
  return close.Run(node_id);
}

}  // namespace

// #78 Z2. Every action here acts on the live tab of a saved row and never
// changes the saved row itself; folders only take the double-click rename.
bool SidebarTreeRowView::HandleTabListPress(const ui::MouseEvent& event) {
  pressed_tab_list_action_ = false;
  pressed_middle_close_ = false;
  if (!is_bound() || exiting_ || is_editing_ || split_drop_target_) {
    return false;
  }
  const SidebarTabListHooks& hooks = owner_->tab_list_hooks();
  const bool saved_page = type_ == tab_tree::TreeNodeType::kSavedPage;
  // R37: the middle button closes the page's tab when released on the row;
  // the saved row stays. Folders and closed pages keep the button.
  if (event.IsOnlyMiddleMouseButton()) {
    if (!saved_page || !running_ || !hooks.close_saved_page_tab) {
      return false;
    }
    pressed_tab_list_action_ = true;
    pressed_middle_close_ = true;
    return true;
  }
  if (!event.IsOnlyLeftMouseButton()) {
    return false;
  }
  // P258: the sound indicator is the mute switch, as on a Chromium tab.
  if (saved_page && !media_indicator_.IsEmpty() &&
      ShouldPaintTrailingState() && !IsTrailingActionAt(event.location()) &&
      GetMirroredRect(MediaIndicatorBounds()).Contains(event.location()) &&
      hooks.toggle_saved_page_muted &&
      hooks.toggle_saved_page_muted.Run(node_id_)) {
    pressed_tab_list_action_ = true;
    return true;
  }
  // K740: only an unmodified double click on the selected title may edit.
  if (event.GetClickCount() == 2 && selected_ && !multi_selected_ &&
      !event.IsCommandDown() && !event.IsShiftDown() &&
      !event.IsControlDown() && !event.IsAltDown() &&
      GetMirroredRect(TitleBounds()).Contains(event.location())) {
    pressed_tab_list_action_ = true;
    owner_->BeginRenameSelectedNode();
    return true;
  }
  return false;
}

bool SidebarTreeRowView::HandleTabListRelease(const ui::MouseEvent& event) {
  const bool middle_close = std::exchange(pressed_middle_close_, false);
  if (!std::exchange(pressed_tab_list_action_, false)) {
    return false;
  }
  const SidebarTabListHooks& hooks = owner_->tab_list_hooks();
  if (middle_close && event.IsMiddleMouseButton() && is_bound() &&
      GetLocalBounds().Contains(event.location()) &&
      hooks.close_saved_page_tab) {
    // Closing rebinds this row; leave the event dispatch first.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(base::IgnoreResult(&RunCloseSavedPageTab),
                       hooks.close_saved_page_tab, node_id_));
  }
  return true;
}

// P403: rebinding already follows every loading change of a live page
// (TabChangedAt -> runtime refresh -> OnSplitGroupsChanged), so reading the
// state here keeps the ring current without its own observer.
void SidebarTreeRowView::UpdateTabListLoading() {
  const SidebarTabListHooks& hooks = owner_->tab_list_hooks();
  const bool loading = is_bound() && !exiting_ &&
                       type_ == tab_tree::TreeNodeType::kSavedPage &&
                       running_ && hooks.saved_page_loading &&
                       hooks.saved_page_loading.Run(node_id_);
  if (!loading_bar_ && !loading) {
    return;
  }
  if (!loading_bar_) {
    loading_bar_ = AddChildView(CreateSidebarTabLoadingBar());
  }
  UpdateSidebarTabLoadingBar(loading_bar_, loading, IconBounds());
}

}  // namespace ahoi::sidebar
