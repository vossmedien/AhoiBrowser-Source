// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Context menu for a ⌘/⇧-click multi-selection of sidebar rows (user
// decision 6 October 2026, Crest community review): move, split, close and
// archive several pages and folders in one step.

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_types.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

bool German() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

std::u16string Text(const char16_t* de, const char16_t* en) {
  return German() ? de : en;
}

}  // namespace

std::vector<base::Uuid> BrowserSidebarHostView::GetMultiSelectionRowOrder() const {
  std::vector<base::Uuid> order =
      tree_view_ ? tree_view_->visible_node_order() : std::vector<base::Uuid>();
  const auto collect = [this, &order](auto&& self, views::View* root) -> void {
    if (!root || !root->GetVisible() || !session_bridge_) {
      return;
    }
    if (auto tab = GetOpenTabForView(root)) {
      if (auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab.get());
          id && !std::ranges::contains(order, *id)) {
        order.push_back(*id);
      }
      return;
    }
    if (auto remote = GetRemoteTabForView(root)) {
      if (remote->tree_node_id &&
          !std::ranges::contains(order, *remote->tree_node_id)) {
        order.push_back(*remote->tree_node_id);
      }
      return;
    }
    for (views::View* child : root->children()) {
      self(self, child);
    }
  };
  collect(collect, open_tabs_container_);
  return order;
}

std::optional<base::Uuid>
BrowserSidebarHostView::GetMultiSelectionActiveNode() const {
  return session_bridge_ && tab_strip_model_
             ? session_bridge_->FindSharedTreeNodeIdForTab(
                   tab_strip_model_->GetActiveTab())
             : std::nullopt;
}

void BrowserSidebarHostView::OnMultiSelectionChanged() {
  const auto update = [this](auto&& self, views::View* root) -> void {
    if (!root || !session_bridge_ || !tree_view_) {
      return;
    }
    if (auto tab = GetOpenTabForView(root)) {
      const auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab.get());
      SetOpenTabMultiSelected(root, tree_view_->has_multi_selection(),
                             id && tree_view_->IsMultiSelected(*id));
      return;
    }
    if (auto remote = GetRemoteTabForView(root)) {
      SetRemoteTabMultiSelected(
          root, tree_view_->has_multi_selection(),
          remote->tree_node_id &&
              tree_view_->IsMultiSelected(*remote->tree_node_id));
      return;
    }
    for (views::View* child : root->children()) {
      self(self, child);
    }
  };
  update(update, open_tabs_container_);
}

bool BrowserSidebarHostView::OnRuntimeMultiSelect(
    base::WeakPtr<tabs::TabInterface> tab,
    const ui::MouseEvent& event) {
  if (!tree_view_ || !session_bridge_ || !tab) {
    return false;
  }
  const auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab.get());
  if (!id) {
    tree_view_->ClearMultiSelection();
    return false;
  }
  const bool handled = tree_view_->HandleMultiSelectClick(*id, event);
  if (handled) {
    // Escape goes to the existing tree handler, without activating a page.
    tree_view_->RequestFocus();
  }
  return handled;
}

bool BrowserSidebarHostView::OnRemoteTabMultiSelect(
    const sync::RemoteTabRecord& tab,
    const ui::MouseEvent& event) {
  if (!tree_view_) {
    return false;
  }
  if (!tab.tree_node_id.has_value()) {
    if (event.IsCommandDown() || event.IsShiftDown()) {
      return true;
    }
    tree_view_->ClearMultiSelection();
    return false;
  }
  const bool handled =
      tree_view_->HandleMultiSelectClick(*tab.tree_node_id, event);
  if (handled) {
    // Route Escape and Delete/Backspace to SidebarTreeView without opening.
    tree_view_->RequestFocus();
  }
  return handled;
}

void BrowserSidebarHostView::DeleteRemoteTab(const sync::RemoteTabRecord& tab) {
  if (!controller_ || controller_->is_search_projection_active() ||
      !tab.tree_node_id.has_value()) {
    return;
  }
  if (tree_view_ && tree_view_->has_multi_selection() &&
      tree_view_->IsMultiSelected(*tab.tree_node_id)) {
    std::ignore = DeleteMultiSelectedNodes(
        tree_view_->multi_selection(), tree_view_->multi_selection_revision());
    return;
  }
  const tab_tree::TabTreeStore::Result result =
      controller_->DeleteNode(*tab.tree_node_id, base::Time::Now());
  if (result != tab_tree::TabTreeStore::Result::kOk) {
    OnMutationFailed(result);
  }
}

bool BrowserSidebarHostView::ShowMultiSelectionMenu(
    const base::Uuid& node_id,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (!tree_view_ || !controller_ || !session_bridge_ || !workspace_service_ ||
      !GetWidget() || context_.scope != ContextMenuScope::kNone) {
    return false;
  }
  const std::vector<base::Uuid> ids = tree_view_->multi_selection();
  if (ids.size() < 2 || !std::ranges::contains(ids, node_id)) {
    return false;
  }
  size_t pages = 0;
  size_t open_tabs = 0;
  std::vector<base::Uuid> temporary;
  std::vector<base::Uuid> deletable_candidates;
  for (const base::Uuid& id : ids) {
    const tab_tree::TreeNode* node = controller_->view_model().GetNode(id);
    tabs::TabInterface* open_tab = session_bridge_->FindTabByTreeNodeId(id);
    if (!node) {
      if (open_tab) {
        ++pages;
        ++open_tabs;
        temporary.push_back(id);
      }
      continue;
    }
    if (!node->is_temporary || !open_tab) {
      deletable_candidates.push_back(id);
    }
    if (node->type != tab_tree::TreeNodeType::kSavedPage) {
      continue;
    }
    ++pages;
    if (open_tab) {
      ++open_tabs;
    }
    if (node->is_temporary) {
      temporary.push_back(id);
    }
  }
  const std::vector<base::Uuid> deletable_roots =
      FilterTopmostSelectedNodes(controller_->view_model(),
                                 deletable_candidates);

  context_.scope = ContextMenuScope::kMultiSelection;
  context_.node_id = node_id;
  ClearContextPageActionTarget();
  auto multi_menu = std::make_unique<menus::ActionMenuModel>(this);
  menus::ActionMenuModel& multi_menu_model = *multi_menu;
  context_.model = std::move(multi_menu);
  context_.model->AddTitle(base::NumberToString16(ids.size()) +
                           Text(u" Einträge ausgewählt", u" items selected"));
  // Ahoi splits hold two to four panes.
  if (pages == ids.size() && pages <= 4) {
    context_.model->AddItem(kMultiOpenInSplitCommand,
                            Text(u"In Split öffnen", u"Open in split"));
  }
  // #59 K5: a new folder around the selected pages; the dialog suggests a name
  // from their titles and hosts and keeps it editable.
  if (pages == ids.size() && ShowTabOrganizationDialog(/*dry_run=*/true)) {
    context_.model->AddItem(
        kMultiNewFolderCommand,
        Text(u"Neuer Ordner aus Auswahl …", u"New folder from selection…"));
  }
  context_move_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  const auto& workspaces = workspace_service_->ordered_workspaces();
  for (size_t index = 0;
       index < workspaces.size() &&
       kMultiMoveToWorkspaceCommandBase + static_cast<int>(index) <
           kCrossLevelMoveCommandBase;
       ++index) {
    if (workspaces[index].id == controller_->view_model().workspace_id()) {
      continue;
    }
    context_move_menu_model_->AddItemWithIcon(
        kMultiMoveToWorkspaceCommandBase + static_cast<int>(index),
        workspaces[index].name,
        menus::WorkspaceMenuIcon(
            workspaces[index].accent_argb, workspaces[index].icon,
            workspaces[index].name,
            GetColorProvider()->GetColor(visual_style::kAccent)));
  }
  if (context_move_menu_model_->GetItemCount() > 0) {
    context_.model->AddSubMenu(
        kMultiMoveSubmenuCommand,
        Text(u"In Workspace verschieben", u"Move to Workspace"),
        context_move_menu_model_.get());
  }
  if (open_tabs > 0) {
    context_.model->AddItem(
        kMultiCloseTabsCommand,
        Text(u"Offene Tabs schließen", u"Close open tabs"));
  }
  if (!temporary.empty() &&
      session_bridge_->CanArchiveTemporaryPages(temporary)) {
    context_.model->AddItem(kMultiArchiveCommand,
                            Text(u"Archivieren", u"Archive"));
  }
  context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
  context_.model->AddItem(kMultiClearSelectionCommand,
                          Text(u"Auswahl aufheben", u"Clear selection"));
  if (!deletable_roots.empty()) {
    context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
    context_.model->AddItem(
        kMultiDeleteCommand,
        l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_MOVE_TO_TRASH));
    multi_menu_model.SetDestructive(kMultiDeleteCommand);
  }
  // #110: one icon on every row, from the menus' one pipeline.
  static constexpr menus::MenuIconSpec kMultiSelectionIcons[] = {
      {kMultiOpenInSplitCommand, &kSplitSceneIcon},
      {kMultiNewFolderCommand, &vector_icons::kFolderFlippableIcon},
      {kMultiMoveSubmenuCommand, &kMoveGroupIcon},
      {kMultiCloseTabsCommand, &kCloseIcon},
      {kMultiArchiveCommand, &vector_icons::kHistoryIcon},
      {kMultiClearSelectionCommand, &kCloseIcon},
  };
  menus::SetMenuIcons(*context_.model,
                      GetColorProvider()->GetColor(ui::kColorMenuIcon),
                      kMultiSelectionIcons);
  if (!deletable_roots.empty()) {
    static constexpr menus::MenuIconSpec kDestructiveIcons[] = {
        {kMultiDeleteCommand, &kDeleteIcon},
    };
    menus::SetMenuIcons(*context_.model,
                        GetColorProvider()->GetColor(visual_style::kErrorText),
                        kDestructiveIcons);
  }

  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_.model.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  base::WeakPtr<BrowserSidebarHostView> alive = weak_ptr_factory_.GetWeakPtr();
  context_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, gfx::Rect(screen_point, gfx::Size()),
      views::MenuAnchorPosition::kTopLeft, source_type);
  if (!alive) {
    return true;
  }
  context_menu_runner_.reset();
  context_.model.reset();
  context_move_menu_model_.reset();
  context_.node_id.reset();
  context_.scope = ContextMenuScope::kNone;
  return true;
}

bool BrowserSidebarHostView::RunMultiSelectionCommand(int command_id) {
  if (context_.scope != ContextMenuScope::kMultiSelection) {
    return false;
  }
  if (!tree_view_ || !controller_ || !session_bridge_) {
    return true;
  }
  const std::vector<base::Uuid> ids = tree_view_->multi_selection();
  if (command_id == kMultiClearSelectionCommand) {
    tree_view_->ClearMultiSelection();
    return true;
  }
  if (command_id == kMultiOpenInSplitCommand) {
    // Each further page joins the split around the first one.
    for (size_t index = 1; index < ids.size(); ++index) {
      if (!CanSplitSavedPages(ids[index], ids.front()) ||
          !SplitSavedPages(ids[index], ids.front())) {
        break;
      }
    }
    tree_view_->ClearMultiSelection();
    return true;
  }
  if (command_id == kMultiNewFolderCommand) {
    // Leave the native menu loop first; the selection stays for the dialog.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(base::IgnoreResult(
                           &BrowserSidebarHostView::ShowTabOrganizationDialog),
                       weak_ptr_factory_.GetWeakPtr(), /*dry_run=*/false));
    return true;
  }
  if (command_id == kMultiCloseTabsCommand) {
    // Leave the native menu loop before prompting or destroying any tab views.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&BrowserSidebarHostView::CloseMultiSelectedTabs,
                       weak_ptr_factory_.GetWeakPtr(), ids,
                       tree_view_->multi_selection_revision()));
    return true;
  }
  if (command_id == kMultiDeleteCommand) {
    // Leave the native menu loop before mutating tree/tabs or prompting.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            base::IgnoreResult(&BrowserSidebarHostView::DeleteMultiSelectedNodes),
            weak_ptr_factory_.GetWeakPtr(), ids,
            tree_view_->multi_selection_revision()));
    return true;
  }
  if (command_id == kMultiArchiveCommand) {
    std::vector<base::Uuid> temporary;
    for (const base::Uuid& id : ids) {
      const tab_tree::TreeNode* node = controller_->view_model().GetNode(id);
      if (node && node->type == tab_tree::TreeNodeType::kSavedPage &&
          node->is_temporary) {
        temporary.push_back(id);
      }
    }
    const size_t count = temporary.size();
    // The selection stays until the archive succeeded, so a failure leaves
    // it intact for another attempt.
    session_bridge_->ArchiveTemporaryPages(
        std::move(temporary),
        base::BindOnce(
            [](base::WeakPtr<BrowserSidebarHostView> view, size_t count,
               bool success) {
              if (!view) {
                return;
              }
              if (success && view->tree_view_) {
                view->tree_view_->ClearMultiSelection();
              }
              view->CompleteArchiveContextTabs(count, success);
            },
            weak_ptr_factory_.GetWeakPtr(), count));
    return true;
  }
  const auto& workspaces = workspace_service_->ordered_workspaces();
  const int index = command_id - kMultiMoveToWorkspaceCommandBase;
  if (index < 0 || static_cast<size_t>(index) >= workspaces.size()) {
    return false;
  }
  const SidebarTreeController::DropTarget target = {
      .workspace_id = workspaces[index].id,
      .target_node_id = std::nullopt,
      .position = SidebarTreeController::DropPosition::kInside};
  const SidebarTreeController::DropExecutionResult result =
      controller_->PerformGroupedDrop(
          ids, target, SidebarTreeController::DropOperation::kMove,
          base::Time::Now());
  tree_view_->ClearMultiSelection();
  if (!result.ok()) {
    OnMutationFailed(result.store_result);
    return true;
  }
  toast::Show(browser_, toast::Event::kMovedToWorkspace,
              workspaces[index].name, ids.size());
  return true;
}

bool BrowserSidebarHostView::DeleteMultiSelectedNodes(
    std::vector<base::Uuid> node_ids,
    uint64_t selection_revision) {
  if (close_all_temporary_ || !tree_view_ || !controller_ || !session_bridge_) {
    return true;
  }
  std::vector<base::Uuid> nodes_to_delete_candidates;
  std::vector<base::Uuid> temporary_tab_ids;
  for (const base::Uuid& id : node_ids) {
    const tab_tree::TreeNode* node = controller_->view_model().GetNode(id);
    tabs::TabInterface* open_tab = session_bridge_->FindTabByTreeNodeId(id);
    if (open_tab && (!node || node->is_temporary)) {
      if (!std::ranges::contains(temporary_tab_ids, id)) {
        temporary_tab_ids.push_back(id);
      }
      continue;
    }
    if (node) {
      nodes_to_delete_candidates.push_back(id);
    }
  }
  const std::vector<base::Uuid> nodes_to_delete = FilterTopmostSelectedNodes(
      controller_->view_model(), nodes_to_delete_candidates);
  if (!nodes_to_delete.empty()) {
    const tab_tree::TabTreeStore::Result result =
        controller_->DeleteNodes(nodes_to_delete, base::Time::Now());
    if (result != tab_tree::TabTreeStore::Result::kOk) {
      OnMutationFailed(result);
      if (temporary_tab_ids.empty()) {
        return true;
      }
    }
  }
  if (!temporary_tab_ids.empty()) {
    CloseMultiSelectedTabs(std::move(temporary_tab_ids), selection_revision);
    return true;
  }
  tree_view_->ClearMultiSelectionIfUnchanged(selection_revision);
  return true;
}

void BrowserSidebarHostView::CloseMultiSelectedTabs(
    std::vector<base::Uuid> ids,
    uint64_t selection_revision) {
  // Share the existing group-close lock with "close all temporary tabs".
  if (close_all_temporary_ || !session_bridge_) {
    return;
  }
  std::vector<content::WebContents*> pages;
  for (const base::Uuid& id : ids) {
    if (tabs::TabInterface* tab = session_bridge_->FindTabByTreeNodeId(id)) {
      multi_selection_closing_tabs_.push_back(tab->GetWeakPtr());
      pages.push_back(tab->GetContents());
    }
  }
  if (pages.empty()) {
    return;
  }
  for (const auto& tab : multi_selection_closing_tabs_) {
    multi_selection_close_subscriptions_.push_back(
        tab->RegisterWillDetach(base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> view,
               uint64_t selection_revision, tabs::TabInterface*,
               tabs::TabInterface::DetachReason reason) {
              if (view && reason == tabs::TabInterface::DetachReason::kDelete) {
                // WillDetach runs before deletion. Check the native weak
                // identities after the tab-mutation scope has unwound.
                base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(
                        &BrowserSidebarHostView::CompleteMultiSelectionClose,
                        view, selection_revision));
              }
            },
            weak_ptr_factory_.GetWeakPtr(), selection_revision)));
  }
  close_all_temporary_ = session::GroupPageClose::Ask(
      std::move(pages),
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> view, bool all_agreed) {
            if (!view) {
              return;
            }
            if (!all_agreed) {
              view->multi_selection_close_subscriptions_.clear();
              view->multi_selection_closing_tabs_.clear();
              view->close_all_temporary_.reset();
              return;
            }
            view->multi_selection_close_agreed_ = true;
            view->close_all_temporary_->ClosePages();
          },
          weak_ptr_factory_.GetWeakPtr()));
}

void BrowserSidebarHostView::CompleteMultiSelectionClose(
    uint64_t selection_revision) {
  if (!multi_selection_close_agreed_ ||
      std::ranges::any_of(multi_selection_closing_tabs_,
                          [](const auto& tab) { return !!tab; })) {
    return;
  }
  const size_t closed = multi_selection_closing_tabs_.size();
  multi_selection_close_agreed_ = false;
  multi_selection_close_subscriptions_.clear();
  multi_selection_closing_tabs_.clear();
  close_all_temporary_.reset();
  if (tree_view_) {
    tree_view_->ClearMultiSelectionIfUnchanged(selection_revision);
  }
  if (closed > 0) {
    toast::Show(browser_, toast::Event::kClosed, std::u16string(), closed);
  }
}

}  // namespace ahoi::sidebar
