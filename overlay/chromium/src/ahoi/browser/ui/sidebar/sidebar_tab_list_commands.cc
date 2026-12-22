// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/privacy/privacy_mode_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_link_copy.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_policy.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi::sidebar {

namespace {

using Result = tab_tree::TabTreeStore::Result;

// Saved pages of `parent` and its folders in the sidebar's depth-first order.
void CollectSavedPages(tab_tree::TabTreeStore* store,
                       const base::Uuid& workspace_id,
                       std::optional<base::Uuid> parent,
                       std::vector<tab_tree::TreeNode>* pages) {
  std::vector<tab_tree::TreeNode> children;
  if (store->GetChildren(workspace_id, parent, &children) != Result::kOk) {
    return;
  }
  for (tab_tree::TreeNode& child : children) {
    if (child.tombstone || child.is_temporary) {
      continue;
    }
    if (child.type == tab_tree::TreeNodeType::kFolder) {
      CollectSavedPages(store, workspace_id, child.id, pages);
    } else if (child.type == tab_tree::TreeNodeType::kSavedPage) {
      pages->push_back(std::move(child));
    }
  }
}

std::vector<base::Uuid> FindDuplicateSavedPageIds(
    tab_tree::TabTreeStore* store,
    const base::Uuid& workspace_id) {
  std::vector<tab_tree::TreeNode> pages;
  CollectSavedPages(store, workspace_id, std::nullopt, &pages);
  std::vector<GURL> urls;
  urls.reserve(pages.size());
  for (const tab_tree::TreeNode& page : pages) {
    urls.push_back(page.url);
  }
  std::vector<base::Uuid> duplicates;
  for (const size_t index : FindDuplicatePageIndices(urls)) {
    duplicates.push_back(pages[index].id);
  }
  return duplicates;
}

std::u16string DuplicateReviewPreview(
    const std::vector<tab_tree::TreeNode>& pages,
    const std::vector<base::Uuid>& duplicate_ids) {
  constexpr size_t kPreviewLimit = 5;
  std::u16string preview;
  size_t listed = 0;
  for (const tab_tree::TreeNode& page : pages) {
    if (!std::ranges::contains(duplicate_ids, page.id)) {
      continue;
    }
    if (listed++ == kPreviewLimit) {
      break;
    }
    preview += u"\n• ";
    preview += page.title.empty() ? base::UTF8ToUTF16(page.url.host())
                                  : page.title;
  }
  if (duplicate_ids.size() > kPreviewLimit) {
    preview += u"\n…";
  }
  return preview;
}

ui::KeyEvent CommandEvent() {
  return ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UNKNOWN,
                      ui::EF_NONE);
}

}  // namespace

// #78 Z2 (P278, R04, P284, K693, K723, K726, K727, P347, K712, K715): the
// keyboard path for tab-list commands that so far lived only in menus. Each
// one acts on the window's active tab and the Workspace the sidebar shows.
bool SidebarTabListAccess::RunListCommand(BrowserSidebarHostView* host,
                                          std::string_view id) {
  SessionBridge* bridge = host->session_bridge_;
  TabStripModel* model = host->tab_strip_model_;
  const std::optional<base::Uuid> workspace_id =
      host->controller_->view_model().workspace_id();
  if (!bridge || !model) {
    return false;
  }
  // #117 K5: only the sidebar rows change; every tab stays open.
  if (id == shortcuts::kCollapseAllFolders) {
    return host->controller_->CollapseAllFolders();
  }
  if (id == shortcuts::kNewGroup || id == shortcuts::kNewGroupWithTab) {
    const bool with_tab = id == shortcuts::kNewGroupWithTab;
    if (!ShowNewGroupDialog(host, with_tab, /*dry_run=*/true)) {
      return false;
    }
    // The command bar is still on screen while its item runs and the overlay
    // shows one panel at a time, so the dialog opens once it is idle.
    base::OnceClosure show = base::BindOnce(
        [](base::WeakPtr<BrowserSidebarHostView> host, bool with_tab) {
          if (host) {
            ShowNewGroupDialog(host.get(), with_tab, /*dry_run=*/false);
          }
        },
        host->weak_ptr_factory_.GetWeakPtr(), with_tab);
    if (host->modal_overlay_controller_) {
      host->modal_overlay_controller_->RunWhenIdle(std::move(show));
    } else {
      std::move(show).Run();
    }
    return true;
  }
  if (id == shortcuts::kToggleBookmarkShelf) {
    host->ToggleBookmarkShelf();
    return true;
  }
  if (id == shortcuts::kOpenBookmarkManager || id == shortcuts::kOpenSplit) {
    host->RunBrowserCommand(id == shortcuts::kOpenSplit
                                ? IDC_NEW_SPLIT_TAB
                                : IDC_SHOW_BOOKMARK_MANAGER,
                            CommandEvent());
    return true;
  }
  tab_tree::TabTreeStore* store = bridge->tab_tree_store();
  if (!store || !workspace_id.has_value()) {
    return false;
  }
  if (id == shortcuts::kCopyTabsAsMarkdown) {
    return CopyTabsAsMarkdown(host, *workspace_id);
  }
  if (id == shortcuts::kCloseDuplicatePins) {
    std::vector<tab_tree::TreeNode> pages;
    CollectSavedPages(store, *workspace_id, std::nullopt, &pages);
    const std::vector<base::Uuid> duplicates =
        FindDuplicateSavedPageIds(store, *workspace_id);
    if (duplicates.empty()) {
      return false;
    }
    if (!host->GetWidget() || host->structure_dialog_widget_) {
      return false;
    }
    const base::WeakPtr<BrowserSidebarHostView> weak =
        host->weak_ptr_factory_.GetWeakPtr();
    const std::u16string count = base::NumberToString16(duplicates.size());
    const std::u16string preview = DuplicateReviewPreview(pages, duplicates);
    auto dialog =
        ui::DialogModel::Builder()
            .SetTitle(host->StructureText(
                u"Doppelte gespeicherte Seiten entfernen?",
                u"Remove duplicate saved pages?"))
            .AddParagraph(ui::DialogModelLabel(host->StructureText(
                count + u" Seiten sind doppelt gespeichert. Prüfe die "
                        u"Liste; erst mit „Entfernen“ werden sie gelöscht."
                        + preview,
                count + u" saved pages are duplicates. Review the list; "
                        u"they are removed only after choosing “Remove”." +
                    preview)))
            .AddOkButton(
                base::BindOnce(
                    [](base::WeakPtr<BrowserSidebarHostView> host,
                       base::Uuid workspace_id,
                       std::vector<base::Uuid> expected_duplicates) {
                      base::SingleThreadTaskRunner::GetCurrentDefault()
                          ->PostTask(
                              FROM_HERE,
                              base::BindOnce(
                                  [](base::WeakPtr<BrowserSidebarHostView> host,
                                     base::Uuid workspace_id,
                                     std::vector<base::Uuid>
                                         expected_duplicates) {
                                    if (!host || !host->controller_ ||
                                        !host->session_bridge_ ||
                                        host->controller_->view_model()
                                                .workspace_id() != workspace_id) {
                                      return;
                                    }
                                    auto* store =
                                        host->session_bridge_->tab_tree_store();
                                    if (!store ||
                                        FindDuplicateSavedPageIds(
                                            store, workspace_id) !=
                                            expected_duplicates) {
                                      host->ShowStructureNotice(
                                          host->StructureText(
                                              u"Doppelte Seiten erneut prüfen",
                                              u"Review duplicate pages again"),
                                          host->StructureText(
                                              u"Die gespeicherten Seiten haben "
                                              u"sich geändert. Es wurde nichts "
                                              u"entfernt.",
                                              u"The saved pages changed. Nothing "
                                              u"was removed."));
                                      return;
                                    }
                                    const Result result =
                                        host->controller_->DeleteNodes(
                                            expected_duplicates,
                                            base::Time::Now());
                                    if (result != Result::kOk) {
                                      static_cast<SidebarTreeViewDelegate*>(
                                          host.get())
                                          ->OnMutationFailed(result);
                                    }
                                  },
                                  host, workspace_id,
                                  std::move(expected_duplicates)));
                    },
                    weak, *workspace_id, duplicates),
                ui::DialogModel::Button::Params().SetLabel(
                    host->StructureText(u"Entfernen", u"Remove")))
            .AddCancelButton(
                base::DoNothing(), ui::DialogModel::Button::Params().SetLabel(
                                      host->StructureText(u"Abbrechen",
                                                          u"Cancel")))
            .Build();
    auto delegate = std::make_unique<views::BubbleDialogModelHost>(
        std::move(dialog), host->workspace_button_,
        views::BubbleBorder::TOP_LEFT);
    delegate->SetDefaultButton(
        static_cast<int>(ui::mojom::DialogButton::kCancel));
    host->structure_dialog_widget_ = views::BubbleDialogDelegate::CreateBubble(
        delegate.get(),
        base::IgnoreArgs<views::Widget::ClosedReason>(base::BindOnce(
            &BrowserSidebarHostView::OnStructureDialogClosed, weak)));
    if (host->structure_dialog_widget_) {
      delegate.release();
      host->structure_dialog_widget_->Show();
    }
    return true;
  }

  tabs::TabInterface* active = model->GetActiveTab();
  if (!active) {
    return false;
  }
  const std::optional<base::Uuid> node_id = bridge->FindTreeNodeIdForTab(active);
  tab_tree::TreeNode node;
  const bool saved = node_id.has_value() &&
                     store->GetNode(*node_id, &node) == Result::kOk &&
                     !node.tombstone && !node.is_temporary &&
                     node.workspace_id == *workspace_id;
  if (id == shortcuts::kGoToPinnedAddress) {
    if (!saved) {
      return false;
    }
    host->UseSavedHome(node.id, /*set_current=*/false);
    return true;
  }
  if (id == shortcuts::kMoveTabUp || id == shortcuts::kMoveTabDown) {
    return MoveActiveTab(host, active, saved ? &node : nullptr,
                         id == shortcuts::kMoveTabDown);
  }
  if (id != shortcuts::kNewTabInGroup && id != shortcuts::kCloseGroup) {
    return false;
  }
  // Both group commands act on the folder that holds the active saved page.
  tab_tree::TreeNode folder;
  if (!saved || !node.parent_id.has_value() ||
      store->GetNode(*node.parent_id, &folder) != Result::kOk ||
      folder.type != tab_tree::TreeNodeType::kFolder) {
    return false;
  }
  if (id == shortcuts::kCloseGroup) {
    std::vector<tab_tree::TreeNode> pages;
    CollectSavedPages(store, *workspace_id, folder.id, &pages);
    std::vector<base::WeakPtr<tabs::TabInterface>> live_tabs;
    for (const tab_tree::TreeNode& page : pages) {
      if (tabs::TabInterface* tab = bridge->FindTabByTreeNodeId(page.id)) {
        live_tabs.push_back(tab->GetWeakPtr());
      }
    }
    // Only the live tabs close; the group and its saved rows stay.
    for (const base::WeakPtr<tabs::TabInterface>& tab : live_tabs) {
      if (tab) {
        tab->Close();
      }
    }
    return !live_tabs.empty();
  }
  const SidebarTreeController::DropTarget target{
      .workspace_id = *workspace_id,
      .target_node_id = folder.id,
      .position = SidebarTreeController::DropPosition::kInside};
  if (host->controller_->ValidateNewSavedPageDrop(target) !=
      SidebarTreeController::DropValidationResult::kAllowed) {
    return false;
  }
  NavigateParams params(host->browser_.get(),
                        GURL(chrome::kChromeUINewTabURL),
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  ::Navigate(&params);
  tabs::TabInterface* opened = tabs::TabInterface::MaybeGetFromContents(
      params.navigated_or_inserted_contents);
  if (!opened) {
    return false;
  }
  if (!host->SaveTemporaryTabAtDrop(opened->GetHandle().raw_value(), target,
                                    /*created_node_id=*/nullptr)) {
    // No stray tab outside the group.
    opened->Close();
    return false;
  }
  return true;
}

bool SidebarTabListAccess::ShowNewGroupDialog(BrowserSidebarHostView* host,
                                              bool with_tab,
                                              bool dry_run) {
  if (!with_tab) {
    if (!dry_run) {
      host->ShowCreateRootGroupDialog();
    }
    return true;
  }
  // Resolved again when the dialog opens: the active tab may have changed.
  SessionBridge* bridge = host->session_bridge_;
  tabs::TabInterface* active =
      host->tab_strip_model_ ? host->tab_strip_model_->GetActiveTab() : nullptr;
  tab_tree::TabTreeStore* store = bridge ? bridge->tab_tree_store() : nullptr;
  if (!active || !store) {
    return false;
  }
  const std::optional<base::Uuid> workspace_id =
      host->controller_->view_model().workspace_id();
  const std::optional<base::Uuid> node_id = bridge->FindTreeNodeIdForTab(active);
  tab_tree::TreeNode node;
  if (workspace_id.has_value() && node_id.has_value() &&
      store->GetNode(*node_id, &node) == Result::kOk && !node.tombstone &&
      !node.is_temporary && node.workspace_id == *workspace_id) {
    if (!dry_run) {
      host->ShowCreateGroupDialog(node.id);
    }
    return true;
  }
  const int handle = active->GetHandle().raw_value();
  if (!host->FindTemporaryTab(handle)) {
    return false;
  }
  if (!dry_run) {
    host->ShowCreateGroupDialogForTemporaryTab(handle);
  }
  return true;
}

bool SidebarTabListAccess::CopyTabsAsMarkdown(BrowserSidebarHostView* host,
                                              const base::Uuid& workspace_id) {
  // The list as the sidebar shows it: saved pages, then the open tabs.
  std::vector<tab_tree::TreeNode> pages;
  CollectSavedPages(host->session_bridge_->tab_tree_store(), workspace_id,
                    std::nullopt, &pages);
  std::vector<std::pair<GURL, std::u16string>> links;
  for (tab_tree::TreeNode& page : pages) {
    links.emplace_back(std::move(page.url), std::move(page.title));
  }
  for (tabs::TabInterface* tab : *host->tab_strip_model_) {
    content::WebContents* contents = tab ? tab->GetContents() : nullptr;
    if (contents && host->FindTemporaryTab(tab->GetHandle().raw_value()) &&
        host->session_bridge_->GetWorkspaceForTab(tab) == workspace_id) {
      links.emplace_back(contents->GetLastCommittedURL(),
                         contents->GetTitle());
    }
  }
  const bool clean = ShouldCleanCopiedLinks(host->browser_);
  std::vector<std::u16string> items;
  for (const auto& [url, title] : links) {
    if (std::optional<std::u16string> item = BuildPageLinkClipboardText(
            clean ? privacy::StripKnownTrackingParameters(url) : url, title,
            PageLinkCopyFormat::kMarkdown)) {
      items.push_back(std::move(*item));
    }
  }
  if (items.empty()) {
    return false;
  }
  {
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(JoinMarkdownList(items));
  }
  toast::Show(host->browser_, toast::Event::kLinkCopied);
  return true;
}

bool SidebarTabListAccess::MoveActiveTab(BrowserSidebarHostView* host,
                                         tabs::TabInterface* active,
                                         const tab_tree::TreeNode* saved,
                                         bool down) {
  if (saved) {
    // A saved page moves among its siblings, folders included.
    std::vector<tab_tree::TreeNode> siblings;
    if (host->session_bridge_->tab_tree_store()->GetChildren(
            saved->workspace_id, saved->parent_id, &siblings) != Result::kOk) {
      return false;
    }
    std::erase_if(siblings, [](const tab_tree::TreeNode& sibling) {
      return sibling.tombstone || sibling.is_temporary;
    });
    const auto it = std::ranges::find(siblings, saved->id,
                                      &tab_tree::TreeNode::id);
    if (it == siblings.end() || (down && std::next(it) == siblings.end()) ||
        (!down && it == siblings.begin())) {
      return false;
    }
    const base::Uuid neighbor = down ? std::next(it)->id : std::prev(it)->id;
    const SidebarTreeController::DropExecutionResult result =
        host->controller_->PerformDrop(
            saved->id,
            {.workspace_id = saved->workspace_id,
             .target_node_id = neighbor,
             .position = down ? SidebarTreeController::DropPosition::kAfter
                              : SidebarTreeController::DropPosition::kBefore},
            SidebarTreeController::DropOperation::kMove, base::Time::Now());
    return result.ok();
  }
  // A temporary tab swaps with the next temporary tab of its Workspace; a
  // split pane keeps its place beside its partner.
  TabStripModel* model = host->tab_strip_model_;
  const int from = model->GetIndexOfTab(active);
  if (from < 0 || active->GetSplit().has_value() ||
      !host->FindTemporaryTab(active->GetHandle().raw_value())) {
    return false;
  }
  const std::optional<base::Uuid> workspace =
      host->session_bridge_->GetWorkspaceForTab(active);
  for (int index = from + (down ? 1 : -1);
       index >= 0 && index < model->count(); index += down ? 1 : -1) {
    tabs::TabInterface* tab = model->GetTabAtIndex(index);
    if (!tab || !host->FindTemporaryTab(tab->GetHandle().raw_value()) ||
        host->session_bridge_->GetWorkspaceForTab(tab) != workspace) {
      continue;
    }
    if (tab->GetSplit().has_value()) {
      return false;
    }
    model->MoveWebContentsAt(from, index, /*select_after_move=*/false);
    return true;
  }
  return false;
}

bool SidebarTabListAccess::RunCommand(BrowserSidebarHostView* host,
                                      std::string_view id) {
  if (id == shortcuts::kCloseAllTabs) {
    host->CloseAllTemporaryTabs(
        ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UNKNOWN, ui::EF_NONE));
    return true;
  }
  if (id == shortcuts::kToggleMuteAllTabs && host->tab_strip_model_) {
    size_t muted = 0;
    size_t unmuted = 0;
    for (tabs::TabInterface* tab : *host->tab_strip_model_) {
      if (content::WebContents* contents = tab ? tab->GetContents() : nullptr) {
        ++(contents->IsAudioMuted() ? muted : unmuted);
      }
    }
    const MuteAllAction action = DecideMuteAll(unmuted, muted);
    if (action == MuteAllAction::kNone) {
      return false;
    }
    for (tabs::TabInterface* tab : *host->tab_strip_model_) {
      if (content::WebContents* contents = tab ? tab->GetContents() : nullptr) {
        SetTabAudioMuted(contents, action == MuteAllAction::kMuteAll,
                         TabMutedReason::kAudioIndicator,
                         /*extension_id=*/std::string());
      }
    }
    return true;
  }
  return RunListCommand(host, id);
}

bool RunBrowserSidebarTabListCommand(views::View* sidebar_host,
                                     std::string_view command_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && SidebarTabListAccess::RunCommand(host, command_id);
}

}  // namespace ahoi::sidebar
