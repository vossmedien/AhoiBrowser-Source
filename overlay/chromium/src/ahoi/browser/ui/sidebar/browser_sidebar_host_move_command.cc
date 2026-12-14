// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"

namespace ahoi::sidebar {

namespace {

// #110: every destination of "Move to" carries the folder icon; the
// Workspaces above them carry their colour mark.
ui::ImageModel MoveMenuFolderIcon(const views::View* view) {
  return menus::MenuIcon(
      vector_icons::kFolderFlippableIcon,
      view->GetColorProvider()->GetColor(ui::kColorMenuIcon));
}

// ADR 0012 section 2 (handoff 082): the command bar's "In Workspace
// verschieben". Same paths as the context menu's "Move to" with the
// Workspace root as destination: the selected folder, else the active saved
// page (with its split group), else the active temporary tab.
void ShowMovedToast(BrowserWindowInterface* browser,
                    const WorkspaceService& workspaces,
                    const base::Uuid& workspace_id,
                    size_t count) {
  std::u16string name;
  for (const auto& workspace : workspaces.ordered_workspaces()) {
    if (workspace.id == workspace_id) {
      name = workspace.name;
      break;
    }
  }
  toast::Show(browser, toast::Event::kMovedToWorkspace, name, count);
}

}  // namespace

bool BrowserSidebarHostView::MoveSelectionToWorkspace(
    const base::Uuid& workspace_id,
    bool dry_run) {
  if (!session_bridge_ || !workspace_service_ || !controller_ ||
      !tab_strip_model_ || !workspace_id.is_valid() ||
      controller_->view_model().workspace_id() == workspace_id) {
    return false;
  }
  if (std::ranges::none_of(workspace_service_->ordered_workspaces(),
                           [&workspace_id](const auto& workspace) {
                             return workspace.id == workspace_id;
                           })) {
    return MoveSelectionAcrossLevels(workspace_id, dry_run);
  }
  const SidebarTreeController::DropTarget drop_target = {
      .workspace_id = workspace_id,
      .target_node_id = std::nullopt,
      .position = SidebarTreeController::DropPosition::kInside};
  tabs::TabInterface* const active = tab_strip_model_->GetActiveTab();

  std::optional<base::Uuid> node_id;
  if (const std::optional<base::Uuid>& selected =
          controller_->view_model().selected_node_id()) {
    const tab_tree::TreeNode* node =
        controller_->view_model().GetNode(*selected);
    if (node && node->type == tab_tree::TreeNodeType::kFolder) {
      node_id = *selected;
    }
  }
  if (!node_id && active) {
    // Saved rows only; a temporary tab takes the save path below.
    node_id = session_bridge_->FindTreeNodeIdForTab(active);
  }

  if (node_id) {
    if (dry_run) {
      return true;
    }
    const std::vector<base::Uuid> source_ids = GetMoveGroupNodeIds(*node_id);
    if (source_ids.empty()) {
      OnMutationFailed(tab_tree::TabTreeStore::Result::kInvalidArgument);
      return false;
    }
    const bool moved_active_tab =
        active &&
        std::ranges::any_of(source_ids, [this, active](const base::Uuid& id) {
          return session_bridge_->FindTabByTreeNodeId(id) == active;
        });
    const SidebarTreeController::DropExecutionResult result =
        controller_->PerformGroupedDrop(
            source_ids, drop_target,
            SidebarTreeController::DropOperation::kMove, base::Time::Now());
    if (!result.ok()) {
      OnMutationFailed(result.store_result);
      return false;
    }
    if (moved_active_tab) {
      // Handoff 011 S1: the window's Workspace follows the moved active tab.
      std::ignore = session_bridge_->SetActiveWorkspaceForWindow(
          browser_, workspace_id, WorkspaceActivationSource::kKeyboard);
    }
    ShowMovedToast(browser_, *workspace_service_, workspace_id, source_ids.size());
    return true;
  }

  if (!active || !FindTemporaryTab(active->GetHandle().raw_value())) {
    return false;
  }
  if (dry_run) {
    return true;
  }
  if (!SaveTemporaryTabAtDrop(active->GetHandle().raw_value(), drop_target,
                              nullptr)) {
    return false;
  }
  std::ignore = session_bridge_->SetActiveWorkspaceForWindow(
      browser_, workspace_id, WorkspaceActivationSource::kKeyboard);
  ShowMovedToast(browser_, *workspace_service_, workspace_id, 1);
  return true;
}

// ADR 0011 WS-ISO-05: the same selection, to a Workspace of another
// Profile. The item's pages reopen there; a confirmation says that sign-ins
// stay behind, and a split that would span two Profiles is refused there.
bool BrowserSidebarHostView::MoveSelectionAcrossLevels(
    const base::Uuid& workspace_id,
    bool dry_run) {
  std::optional<SwitcherWorkspace> target;
  for (const SwitcherWorkspace& workspace : CrossLevelTargets()) {
    if (workspace.key.workspace_id == workspace_id) {
      target = workspace;
    }
  }
  if (!target) {
    return false;
  }
  tabs::TabInterface* const active = tab_strip_model_->GetActiveTab();
  std::vector<base::Uuid> roots;
  if (const std::optional<base::Uuid>& selected =
          controller_->view_model().selected_node_id()) {
    const tab_tree::TreeNode* node =
        controller_->view_model().GetNode(*selected);
    if (node && node->type == tab_tree::TreeNodeType::kFolder) {
      roots = {*selected};
    }
  }
  if (roots.empty()) {
    roots = CrossLevelRootsForTab(active);
  }
  if (roots.empty() || dry_run) {
    return !roots.empty();
  }
  const bool follow = CrossLevelMoveTakesActiveTab(roots);
  // The command bar closes first; the confirmation opens after it.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             std::vector<base::Uuid> roots, SwitcherWorkspace target,
             bool follow) {
            if (host) {
              host->RequestCrossLevelMove(std::move(roots), target, follow,
                                          nullptr);
            }
          },
          weak_ptr_factory_.GetWeakPtr(), std::move(roots), *target, follow));
  return true;
}

std::optional<int> BrowserSidebarHostView::AddMoveDestinationCommand(
    const base::Uuid& workspace_id,
    std::optional<base::Uuid> folder_id) {
  // Destination IDs and submenu IDs share the same native menu tree. Keep
  // the two ranges provably disjoint even for unusually large profiles.
  constexpr size_t kMaximumDestinationCount =
      kMoveToWorkspaceSubmenuCommandBase - kMoveToDestinationCommandBase;
  if (context_.move_destinations.size() >= kMaximumDestinationCount) {
    return std::nullopt;
  }
  const int command_id = kMoveToDestinationCommandBase +
                         static_cast<int>(context_.move_destinations.size());
  context_.move_destinations.push_back(
      {.workspace_id = workspace_id, .folder_id = std::move(folder_id)});
  return command_id;
}

void BrowserSidebarHostView::AppendMoveDestinationFolder(
    ui::SimpleMenuModel* parent_menu,
    const base::Uuid& workspace_id,
    const MoveDestinationFolder& folder) {
  CHECK(parent_menu);
  if (folder.children.empty() && folder.selectable) {
    if (const std::optional<int> command_id =
            AddMoveDestinationCommand(workspace_id, folder.id)) {
      parent_menu->AddItemWithIcon(*command_id, folder.title,
                                   MoveMenuFolderIcon(this));
    }
    return;
  }

  auto submenu = std::make_unique<ui::SimpleMenuModel>(this);
  if (folder.selectable) {
    if (const std::optional<int> command_id =
            AddMoveDestinationCommand(workspace_id, folder.id)) {
      submenu->AddItemWithIcon(
          *command_id, l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_THIS_GROUP),
          MoveMenuFolderIcon(this));
    }
  }
  if (submenu->GetItemCount() > 0 && !folder.children.empty()) {
    submenu->AddSeparator(ui::NORMAL_SEPARATOR);
  }
  for (const MoveDestinationFolder& child : folder.children) {
    AppendMoveDestinationFolder(submenu.get(), workspace_id, child);
  }
  if (submenu->GetItemCount() == 0) {
    return;
  }

  const int submenu_command_id =
      kMoveToWorkspaceSubmenuCommandBase +
      static_cast<int>(context_move_submenu_models_.size());
  ui::SimpleMenuModel* raw_submenu = submenu.get();
  context_move_submenu_models_.push_back(std::move(submenu));
  parent_menu->AddSubMenuWithIcon(submenu_command_id, folder.title, raw_submenu,
                                  MoveMenuFolderIcon(this));
}

bool BrowserSidebarHostView::BuildMoveToMenu(const tab_tree::TreeNode* source) {
  context_.move_destinations.clear();
  context_move_submenu_models_.clear();
  context_move_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);

  tab_tree::TabTreeSnapshot snapshot;
  if (session_bridge_->tab_tree_store()->ExportSnapshot(&snapshot) !=
      tab_tree::TabTreeStore::Result::kOk) {
    context_move_menu_model_.reset();
    return false;
  }

  const std::vector<MoveDestinationWorkspace> workspaces =
      BuildMoveDestinationMenuModel(workspace_service_->ordered_workspaces(),
                                    snapshot, source);
  for (const MoveDestinationWorkspace& workspace : workspaces) {
    auto workspace_menu = std::make_unique<ui::SimpleMenuModel>(this);
    if (workspace.root_selectable) {
      if (const std::optional<int> command_id =
              AddMoveDestinationCommand(workspace.id, std::nullopt)) {
        workspace_menu->AddItemWithIcon(
            *command_id,
            l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_WORKSPACE_ROOT),
            MoveMenuFolderIcon(this));
      }
    }
    if (workspace_menu->GetItemCount() > 0 && !workspace.folders.empty()) {
      workspace_menu->AddSeparator(ui::NORMAL_SEPARATOR);
    }
    for (const MoveDestinationFolder& folder : workspace.folders) {
      AppendMoveDestinationFolder(workspace_menu.get(), workspace.id, folder);
    }
    if (workspace_menu->GetItemCount() == 0) {
      continue;
    }

    // #110: the Workspace's colour and emoji as its icon, not a text prefix.
    const int submenu_command_id =
        kMoveToWorkspaceSubmenuCommandBase +
        static_cast<int>(context_move_submenu_models_.size());
    ui::SimpleMenuModel* raw_workspace_menu = workspace_menu.get();
    context_move_submenu_models_.push_back(std::move(workspace_menu));
    context_move_menu_model_->AddSubMenuWithIcon(
        submenu_command_id, workspace.name, raw_workspace_menu,
        menus::WorkspaceMenuIcon(
            workspace.accent_argb, workspace.icon, workspace.name,
            GetColorProvider()->GetColor(visual_style::kAccent)));
  }
  if (context_.move_destinations.empty()) {
    context_move_menu_model_.reset();
    context_move_submenu_models_.clear();
    return false;
  }
  return true;
}

// ui::SimpleMenuModel::Delegate:
}  // namespace ahoi::sidebar
