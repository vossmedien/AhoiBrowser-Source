// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"

#include <algorithm>
#include <array>

#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/rtl.h"
#include "base/i18n/time_formatting.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"
#include "ui/base/page_transition_types.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
std::u16string BrowserSidebarHostView::StructureText(
    std::u16string_view german,
    std::u16string_view english) {
  return std::u16string(base::StartsWith(base::i18n::GetConfiguredLocale(),
                                         "de",
                                         base::CompareCase::INSENSITIVE_ASCII)
                            ? german
                            : english);
}

void BrowserSidebarHostView::BuildArchiveMenus(ui::SimpleMenuModel& into) {
  context_.archive_workspace_id = controller_->view_model().workspace_id();
  into.AddItem(kArchiveList,
               StructureText(u"Archiv durchsuchen …", u"Search archive…"));
  context_.archive_policy_model = std::make_unique<ui::SimpleMenuModel>(this);
  // Contract: the setting explains that tabs move to a restorable archive and
  // are never deleted, and which pages stay.
  context_.archive_policy_model->AddTitle(StructureText(
      u"Verschiebt geeignete inaktive temporäre Tabs ins wiederherstellbare "
      u"Archiv – nichts wird gelöscht. Gespeicherte, angeheftete und "
      u"geschützte Seiten bleiben offen.",
      u"Moves eligible inactive temporary tabs to the restorable archive – "
      u"nothing is deleted. Saved, pinned and protected pages stay open."));
  context_.archive_policy_model->AddSeparator(ui::NORMAL_SEPARATOR);
  const std::array labels = {
      StructureText(u"Nie (Standard)", u"Never (default)"),
      StructureText(u"Nach 12 Stunden", u"After 12 hours"),
      StructureText(u"Nach 24 Stunden", u"After 24 hours"),
      StructureText(u"Nach 7 Tagen", u"After 7 days"),
      StructureText(u"Nach 30 Tagen", u"After 30 days")};
  int policy_command = kArchivePolicyCommandBase;
  for (const auto& label : labels)
    context_.archive_policy_model->AddCheckItem(policy_command++, label);
  into.AddSubMenu(kArchivePolicy,
                  StructureText(u"Inaktive temporäre Tabs archivieren",
                                u"Archive inactive temporary tabs"),
                  context_.archive_policy_model.get());
}

std::vector<base::Uuid> BrowserSidebarHostView::ContextArchiveNodes() const {
  if (context_.node_id && session_bridge_)
    return session_bridge_->GetArchivePageGroup(*context_.node_id);
  auto* tab = context_.runtime_tab.get();
  if (!tab || !session_bridge_)
    return {};
  auto* model = session_bridge_->FindTabStripModelForTab(tab);
  if (!model || model != tab_strip_model_)
    return {};
  std::vector<base::Uuid> result;
  auto append = [&](tabs::TabInterface* member) {
    const auto id = session_bridge_->FindSharedTreeNodeIdForTab(member);
    if (!id)
      return false;
    result.push_back(*id);
    return true;
  };
  if (tab->GetSplit()) {
    const auto* split = model->GetSplitData(*tab->GetSplit());
    if (!split)
      return {};
    for (auto* member : split->ListTabs())
      if (!append(member))
        return {};
  } else if (!append(tab))
    return {};
  return result;
}

void BrowserSidebarHostView::ArchiveContextTabs() {
  auto nodes = ContextArchiveNodes();
  const size_t count = nodes.size();
  session_bridge_->ArchiveTemporaryPages(
      std::move(nodes),
      base::BindOnce(&BrowserSidebarHostView::CompleteArchiveContextTabs,
                     weak_ptr_factory_.GetWeakPtr(), count));
}

void BrowserSidebarHostView::CompleteArchiveContextTabs(size_t count,
                                                        bool success) {
  if (success) {
    toast::Show(browser_, toast::Event::kArchived, std::u16string(),
                std::max<size_t>(count, 1));
  }
  CompleteArchiveAction(success);
}

void BrowserSidebarHostView::CompleteArchiveAction(bool success) {
  if (success) {
    ScheduleRuntimePresentationRefresh();
    return;
  }
  ShowStructureNotice(
      StructureText(u"Aktion noch nicht abgeschlossen",
                    u"Action not completed"),
      StructureText(
          u"Die Aktion konnte nicht abgeschlossen werden. Aktive, geschützte "
          u"oder noch nicht gespeicherte Tabs bleiben erhalten. Fehlt der "
          u"ursprüngliche Ordner, wähle im Archiv ausdrücklich "
          u"„Wiederherstellen in …“.",
          u"The action could not complete. Active, protected or not yet "
          u"persisted tabs are retained. If the original folder is missing, "
          u"explicitly choose “Restore in…” in the archive."));
}

void BrowserSidebarHostView::ShowArchiveRestoreMenu(base::Uuid entry_id) {
  if (!GetWidget() || context_.scope != ContextMenuScope::kNone)
    return;
  const auto entries = session_bridge_->GetArchivedPages();
  if (std::ranges::none_of(
          entries, [&](const auto& entry) { return entry.id == entry_id; }))
    return;
  context_.scope = ContextMenuScope::kArchive;
  context_.archive_id = entry_id;
  context_.model = std::make_unique<ui::SimpleMenuModel>(this);
  context_.model->AddItem(
      kRestoreArchiveOriginal,
      StructureText(u"Am ursprünglichen Ort wiederherstellen",
                    u"Restore at original location"));
  if (BuildMoveToMenu(nullptr))
    context_.model->AddSubMenu(
        kRestoreArchiveElsewhere,
        StructureText(u"Wiederherstellen in …", u"Restore in…"),
        context_move_menu_model_.get());
  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_.model.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  base::WeakPtr<BrowserSidebarHostView> alive =
      weak_ptr_factory_.GetWeakPtr();
  context_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, workspace_button_->GetBoundsInScreen(),
      views::MenuAnchorPosition::kTopLeft, ui::mojom::MenuSourceType::kNone);
  if (!alive) {
    // A command closed the window inside the nested menu loop; the
    // members below belong to the destroyed view.
    return;
  }
  context_menu_runner_.reset();
  context_.model.reset();
  context_move_menu_model_.reset();
  context_move_submenu_models_.clear();
  context_.move_destinations.clear();
  context_.archive_id.reset();
  context_.scope = ContextMenuScope::kNone;
}

void BrowserSidebarHostView::ShowStructureNotice(std::u16string title,
                                                 std::u16string body) {
  if (context_.scope != ContextMenuScope::kNone) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&BrowserSidebarHostView::ShowStructureNotice,
                                  weak_ptr_factory_.GetWeakPtr(),
                                  std::move(title), std::move(body)));
    return;
  }
  if (!GetWidget() || structure_dialog_widget_)
    return;
  auto dialog = ui::DialogModel::Builder()
                    .SetTitle(std::move(title))
                    .AddParagraph(ui::DialogModelLabel(std::move(body)))
                    .AddOkButton(base::DoNothing())
                    .Build();
  auto delegate = std::make_unique<views::BubbleDialogModelHost>(
      std::move(dialog), workspace_button_, views::BubbleBorder::TOP_LEFT);
  structure_dialog_widget_ = views::BubbleDialogDelegate::CreateBubble(
      delegate.get(),
      base::IgnoreArgs<views::Widget::ClosedReason>(
          base::BindOnce(&BrowserSidebarHostView::OnStructureDialogClosed,
                         weak_ptr_factory_.GetWeakPtr())));
  if (structure_dialog_widget_) {
    delegate.release();
    structure_dialog_widget_->Show();
  }
}

void BrowserSidebarHostView::OnStructureDialogClosed() {
  // Native deactivation closes a bubble inside BubbleWidgetObserver. Its
  // callback still uses the delegate after notifying us, so keep the widget
  // (and its owned model host) alive until that dispatch has returned. Moving
  // it out also prevents a later close task from clearing a newly opened dialog.
  std::unique_ptr<views::Widget> closed_widget =
      std::move(structure_dialog_widget_);
  if (closed_widget) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<views::Widget> widget) {
              PrepareDialogWidgetForDestruction(widget.get(),
                                                /*remove_views=*/true);
              widget.reset();
            },
            std::move(closed_widget)));
  }
}

void BrowserSidebarHostView::UseSavedHome(base::Uuid node_id,
                                          bool set_current) {
  tab_tree::TreeNode node;
  auto* store = session_bridge_->tab_tree_store();
  if (store->GetNode(node_id, &node) != tab_tree::TabTreeStore::Result::kOk ||
      node.tombstone || node.is_temporary ||
      node.type != tab_tree::TreeNodeType::kSavedPage)
    return;
  auto* tab = session_bridge_->FindTabByTreeNodeId(node_id);
  if (tab && session_bridge_->FindTabStripModelForTab(tab) != tab_strip_model_)
    return;
  if (set_current) {
    if (!tab || !tab->GetContents())
      return;
    const auto result = store->SetSavedPageHome(
        node_id, tab->GetContents()->GetLastCommittedURL(), base::Time::Now());
    if (result != tab_tree::TabTreeStore::Result::kOk)
      OnMutationFailed(result);
    return;
  }
  if (!tab_tree::GetSharedHomeTarget(node) || node.home_url.is_empty()) {
    ShowStructureNotice(
        StructureText(u"Ausgangsadresse fehlt", u"Home address unavailable"),
        StructureText(
            u"Diese Ausgangsadresse ist auf diesem Gerät nicht verfügbar. Du "
            u"kannst eine eigene über „Aktuelle Seite als Ausgangsadresse "
            u"setzen“ festlegen.",
            u"This Home address is unavailable on this device. Use “Set "
            u"current page as Home address” to choose your own."));
    return;
  }
  if (!tab) {
    const auto opened = MaterializeSavedPage(node, true, true);
    if (!opened.valid)
      ShowStructureNotice(
          StructureText(u"Ausgangsadresse nicht geöffnet",
                        u"Home address not opened"),
          StructureText(u"Die Seite konnte auf diesem Gerät nicht geöffnet "
                        u"werden. Der gespeicherte Tab bleibt unverändert.",
                        u"The page could not be opened on this device. The "
                        u"saved tab is unchanged."));
    return;
  }
  // Explicit navigation through Chromium retains its BeforeUnload contract;
  // ordinary navigation, close/unload and incoming Home never enter this path.
  content::NavigationController::LoadURLParams params(node.home_url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  tab->GetContents()->GetController().LoadURLWithParams(params);
}
}  // namespace ahoi::sidebar
