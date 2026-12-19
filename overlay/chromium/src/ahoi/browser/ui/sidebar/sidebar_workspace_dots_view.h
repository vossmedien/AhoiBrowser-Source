// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_WORKSPACE_DOTS_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_WORKSPACE_DOTS_VIEW_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace views {
class Button;
}  // namespace views

namespace ahoi::sidebar {

// One dot of the Workspace strip, in the sidebar's Workspace order.
struct SidebarWorkspaceDotItem {
  base::Uuid workspace_id;
  std::u16string name;
  bool active = false;
  std::optional<uint32_t> accent_argb;

  bool operator==(const SidebarWorkspaceDotItem&) const = default;
};

// WP-14: the compact slider-like strip above the sidebar footer with one dot
// per Workspace and the active one emphasized. Dots keep the sidebar's own
// Workspace order (the switcher of ADR 0011 step 2), activate through the
// host's existing Workspace activation and hold no state of their own: every
// Refresh() asks the host for the current projection, nothing is stored or
// persisted here.
class SidebarWorkspaceDotsView final : public views::View {
  METADATA_HEADER(SidebarWorkspaceDotsView, views::View)

 public:
  // Current Workspaces in sidebar order; runs on every Refresh().
  using ItemsProvider =
      base::RepeatingCallback<std::vector<SidebarWorkspaceDotItem>()>;
  using ActivateCallback = base::RepeatingCallback<void(const base::Uuid&)>;

  SidebarWorkspaceDotsView(ItemsProvider items_provider,
                           ActivateCallback activate_callback);
  SidebarWorkspaceDotsView(const SidebarWorkspaceDotsView&) = delete;
  SidebarWorkspaceDotsView& operator=(const SidebarWorkspaceDotsView&) = delete;
  ~SidebarWorkspaceDotsView() override;

  // Rebuilds the dots when the host's projection changed and hides the strip
  // for fewer than two Workspaces. Focus inside the strip stays on the strip.
  void Refresh();

  // The strip inside `sidebar_host`, or nullptr. The host's existing refresh
  // path reaches its strip through this lookup, which keeps
  // browser_sidebar_host_view.h inside its source line budget.
  static SidebarWorkspaceDotsView* FromHost(views::View& sidebar_host);
  static void RefreshInHost(views::View& sidebar_host);

  // Moves focus to the neighbouring dot with wrap-around.
  bool FocusRelativeDot(int delta);
  // The dot Tab/Shift+Tab enters for this strip: the active Workspace's dot.
  views::Button* selected_dot() const;

  // Test seams.
  size_t dot_count() const { return dots_.size(); }
  views::Button* dot_at_for_testing(size_t index) const;

 private:
  void RebuildDots();
  bool ContainsFocusedDot() const;
  // Activation is posted: the Workspace change rebuilds this strip
  // synchronously, which must not destroy the dot that is still dispatching the
  // click or key event that asked for it.
  void ScheduleActivate(const base::Uuid& workspace_id);

  const ItemsProvider items_provider_;
  const ActivateCallback activate_callback_;
  std::vector<SidebarWorkspaceDotItem> items_;
  std::vector<raw_ptr<views::Button>> dots_;
  size_t active_index_ = 0;
  base::WeakPtrFactory<SidebarWorkspaceDotsView> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_WORKSPACE_DOTS_VIEW_H_
