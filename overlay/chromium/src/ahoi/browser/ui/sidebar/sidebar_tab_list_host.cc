// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/session/cross_level_move.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_hooks.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_policy.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_import.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_alert.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/class_property.h"
#include "ui/base/dragdrop/os_exchange_data.h"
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
#include "url/origin.h"

namespace ahoi::sidebar {

// One undoable tab-list action per sidebar host (#78 AC 4, #79 AC 5).
struct SidebarTabListUndo {
  enum class Kind { kClosedTabs, kOpenedTabs, kTreeImport };
  struct ClosedTab {
    base::WeakPtr<tabs::TabInterface> tab;
    GURL url;
    int index = 0;
  };

  Kind kind = Kind::kClosedTabs;
  // The saved tree's latest undo entry when this action ran. A newer saved
  // tree change owns ⌘Z first and makes this record stale.
  std::optional<session::LatestTreeUndo> tree_stamp;
  std::optional<base::Uuid> workspace_id;
  base::TimeTicks recorded_at;
  std::vector<ClosedTab> closed_tabs;
  std::vector<base::WeakPtr<tabs::TabInterface>> opened_tabs;
  size_t tree_imports = 0;
  bool undo_remote_tree_delete = false;
};

struct SidebarTabListState {
  std::optional<SidebarTabListUndo> undo;
  bool close_all_confirmed = false;
};

}  // namespace ahoi::sidebar

DEFINE_UI_CLASS_PROPERTY_TYPE(ahoi::sidebar::SidebarTabListState*)

namespace ahoi::sidebar {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SidebarTabListState, kSidebarTabListStateKey)

// ⌘Z also reaches the sidebar from an editable page field; an old close-all
// must not surprise someone who has long since moved on.
constexpr base::TimeDelta kTabListUndoLifetime = base::Minutes(2);

SidebarTabListState& StateFor(views::View* host) {
  SidebarTabListState* state = host->GetProperty(kSidebarTabListStateKey);
  if (!state) {
    state = host->SetProperty(kSidebarTabListStateKey,
                              std::make_unique<SidebarTabListState>());
  }
  return *state;
}

bool SameTreeStamp(const std::optional<session::LatestTreeUndo>& a,
                   const std::optional<session::LatestTreeUndo>& b) {
  if (a.has_value() != b.has_value()) {
    return false;
  }
  return !a.has_value() ||
         (a->kind == b->kind && a->subject_node_id == b->subject_node_id &&
          a->created_at == b->created_at);
}

BrowserSidebarHostView* FindHost(views::View* view) {
  for (; view; view = view->parent()) {
    if (auto* host = views::AsViewClass<BrowserSidebarHostView>(view)) {
      return host;
    }
  }
  return nullptr;
}

void AppendFolderPages(const drag::ExternalDropFolder& folder,
                       std::vector<drag::ExternalDropPage>* pages) {
  for (const drag::ExternalDropFolder::Entry& entry : folder.entries) {
    if (pages->size() >= drag::kMaxExternalDropTabs) {
      return;
    }
    if (entry.page.has_value()) {
      pages->push_back(*entry.page);
    } else if (entry.folder.has_value()) {
      AppendFolderPages(*entry.folder, pages);
    }
  }
}

}  // namespace

SidebarImportedNode ImportedNodeFromDroppedFolder(
    const drag::ExternalDropFolder& folder) {
  // An untitled bookmark folder must not refuse the whole import.
  SidebarImportedNode node(
      folder.title.empty() ? SidebarTabListText(u"Lesezeichen", u"Bookmarks")
                           : folder.title,
      GURL());
  for (const drag::ExternalDropFolder::Entry& entry : folder.entries) {
    if (entry.page.has_value()) {
      node.children.emplace_back(entry.page->title, entry.page->url);
    } else if (entry.folder.has_value()) {
      node.children.push_back(ImportedNodeFromDroppedFolder(*entry.folder));
    }
  }
  return node;
}

bool IsSidebarTabLoading(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  return contents && contents->ShouldShowLoadingUI();
}

bool ToggleSidebarTabMuted(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents) {
    return false;
  }
  SetTabAudioMuted(contents, !contents->IsAudioMuted(),
                   TabMutedReason::kAudioIndicator,
                   /*extension_id=*/std::string());
  return true;
}

namespace {

// Opens dropped links and files as tabs from `index` on and keeps them
// undoable with ⌘Z in `host`.
bool OpenExternalDropAt(BrowserWindowInterface* browser,
                        int index,
                        const ui::OSExchangeData& data,
                        BrowserSidebarHostView* host) {
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  const std::optional<drag::ExternalTabDrop> drop =
      drag::ReadExternalTabDrop(data);
  if (!model || index < 0 || index > model->count() || !drop.has_value()) {
    return false;
  }
  // Temporary tabs have no folders: a dropped bookmark folder opens its
  // pages here, bounded like any other multi-link drop.
  std::vector<drag::ExternalDropPage> pages = drop->pages;
  for (const drag::ExternalDropFolder& folder : drop->folders) {
    AppendFolderPages(folder, &pages);
  }
  if (pages.size() > drag::kMaxExternalDropTabs) {
    pages.resize(drag::kMaxExternalDropTabs);
  }
  const std::optional<url::Origin> initiator = data.GetRendererTaintedOrigin();
  std::vector<base::WeakPtr<tabs::TabInterface>> opened;
  for (const drag::ExternalDropPage& page : pages) {
    NavigateParams params(browser, page.url, ui::PAGE_TRANSITION_LINK);
    params.disposition = opened.empty()
                             ? WindowOpenDisposition::kNewForegroundTab
                             : WindowOpenDisposition::kNewBackgroundTab;
    params.tabstrip_index = index;
    params.tabstrip_add_types |= AddTabTypes::ADD_FORCE_INDEX;
    if (initiator.has_value()) {
      params.initiator_origin = *initiator;
    }
    ::Navigate(&params);
    if (tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(
            params.navigated_or_inserted_contents)) {
      opened.push_back(tab->GetWeakPtr());
      index = model->GetIndexOfTab(tab) + 1;
    }
  }
  if (opened.empty()) {
    return false;
  }
  if (host) {
    SidebarTabListAccess::RecordOpenedTabs(host, std::move(opened));
  }
  return true;
}

}  // namespace

bool OpenExternalDropBesideTab(views::View* row,
                               tabs::TabInterface* anchor,
                               const ui::OSExchangeData& data,
                               bool after) {
  BrowserWindowInterface* browser =
      anchor ? anchor->GetBrowserWindowInterface() : nullptr;
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  const int anchor_index = model ? model->GetIndexOfTab(anchor) : -1;
  return anchor_index >= 0 &&
         OpenExternalDropAt(browser, anchor_index + (after ? 1 : 0), data,
                            FindHost(row));
}

void SidebarTabListAccess::InstallOpenTabs(BrowserSidebarHostView* host) {
  CHECK(host && host->open_tabs_container_);
  const base::WeakPtr<BrowserSidebarHostView> weak =
      host->weak_ptr_factory_.GetWeakPtr();
  OpenTabsAreaActions actions;
  // P313: a double click below the open tabs opens a new tab.
  actions.open_new_tab = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        if (host) {
          host->RunBrowserCommand(
              IDC_NEW_TAB, ui::KeyEvent(ui::EventType::kKeyPressed,
                                        ui::VKEY_UNKNOWN, ui::EF_NONE));
        }
      },
      weak);
  // #79: links, files and bookmarks dropped on the open tabs (also on an
  // empty list) open at the end of the tab strip.
  actions.drop_external = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host,
         const ui::OSExchangeData& data) {
        return host && host->tab_strip_model_ &&
               OpenExternalDropAt(host->browser_,
                                  host->tab_strip_model_->count(), data,
                                  host.get());
      },
      weak);
  SetOpenTabsAreaActions(host->open_tabs_container_, std::move(actions));
}

void SidebarTabListAccess::RecordOpenedTabs(
    BrowserSidebarHostView* host,
    std::vector<base::WeakPtr<tabs::TabInterface>> tabs) {
  SidebarTabListUndo undo;
  undo.kind = SidebarTabListUndo::Kind::kOpenedTabs;
  undo.tree_stamp = host->session_bridge_->GetLatestTreeUndo();
  undo.recorded_at = base::TimeTicks::Now();
  undo.opened_tabs = std::move(tabs);
  StateFor(host).undo = std::move(undo);
}

void SidebarTabListAccess::Install(BrowserSidebarHostView* host) {
  CHECK(host && host->tree_view_);
  const base::WeakPtr<BrowserSidebarHostView> weak =
      host->weak_ptr_factory_.GetWeakPtr();
  SidebarTabListHooks hooks;
  hooks.toggle_saved_page_muted = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host, const base::Uuid& id) {
        tabs::TabInterface* tab =
            host ? host->session_bridge_->FindTabByTreeNodeId(id) : nullptr;
        // Only the sound indicators are a mute switch.
        const std::optional<tabs::TabAlert> alert =
            tab ? host->GetMediaAlertForTab(tab) : std::nullopt;
        return (alert == tabs::TabAlert::kAudioPlaying ||
                alert == tabs::TabAlert::kAudioMuting) &&
               ToggleSidebarTabMuted(tab);
      },
      weak);
  hooks.close_saved_page_tab = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host, const base::Uuid& id) {
        tabs::TabInterface* tab =
            host ? host->session_bridge_->FindTabByTreeNodeId(id) : nullptr;
        // Only the live tab closes; the saved row is never deleted here.
        if (tab) {
          tab->Close();
        }
        return tab != nullptr;
      },
      weak);
  hooks.saved_page_loading = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host, const base::Uuid& id) {
        return host && IsSidebarTabLoading(
                           host->session_bridge_->FindTabByTreeNodeId(id));
      },
      weak);
  hooks.drop_external = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host,
         const ui::OSExchangeData& data,
         const SidebarTreeController::DropTarget& target) {
        if (!host) {
          return false;
        }
        const std::optional<drag::ExternalTabDrop> drop =
            drag::ReadExternalTabDrop(data);
        if (!drop.has_value()) {
          return false;
        }
        std::vector<SidebarImportedNode> roots;
        for (const drag::ExternalDropPage& page : drop->pages) {
          roots.emplace_back(page.title, page.url);
        }
        for (const drag::ExternalDropFolder& folder : drop->folders) {
          roots.push_back(ImportedNodeFromDroppedFolder(folder));
        }
        // Each root takes the slot right after the previous one, so the
        // drop keeps its order; every row is new, none is rewritten.
        const base::Time now = base::Time::Now();
        SidebarTreeController::DropTarget slot = target;
        size_t created = 0;
        for (const SidebarImportedNode& root : roots) {
          base::Uuid root_id;
          const tab_tree::TabTreeStore::Result result =
              host->controller_->CreateImportedNodeAtDrop(slot, root, now,
                                                          &root_id);
          if (result != tab_tree::TabTreeStore::Result::kOk) {
            if (created == 0) {
              static_cast<SidebarTreeViewDelegate*>(host.get())
                  ->OnMutationFailed(result);
            }
            break;
          }
          ++created;
          slot = {.workspace_id = target.workspace_id,
                  .target_node_id = root_id,
                  .position = SidebarTreeController::DropPosition::kAfter};
        }
        if (created > 1) {
          // One ⌘Z removes the whole drop, not only its last root.
          SidebarTabListUndo undo;
          undo.kind = SidebarTabListUndo::Kind::kTreeImport;
          undo.tree_stamp = host->session_bridge_->GetLatestTreeUndo();
          undo.recorded_at = base::TimeTicks::Now();
          undo.tree_imports = created;
          StateFor(host.get()).undo = std::move(undo);
        }
        return created > 0;
      },
      weak);
  host->tree_view_->SetTabListHooks(std::move(hooks));
}

bool SidebarTabListAccess::Undo(BrowserSidebarHostView* host) {
  SidebarTabListState& state = StateFor(host);
  if (!state.undo.has_value()) {
    return false;
  }
  // ⌘Z in a page's text field reaches the sidebar first (0121). Never let
  // it close or reopen tabs instead of undoing what was typed.
  tabs::TabInterface* active =
      host->tab_strip_model_ ? host->tab_strip_model_->GetActiveTab() : nullptr;
  if (active && active->GetContents() &&
      active->GetContents()->IsFocusedElementEditable()) {
    return false;
  }
  SidebarTabListUndo undo = std::move(*state.undo);
  state.undo.reset();
  if (base::TimeTicks::Now() - undo.recorded_at > kTabListUndoLifetime ||
      !SameTreeStamp(undo.tree_stamp,
                     host->session_bridge_->GetLatestTreeUndo())) {
    return false;
  }
  switch (undo.kind) {
    case SidebarTabListUndo::Kind::kOpenedTabs: {
      bool closed = false;
      for (const base::WeakPtr<tabs::TabInterface>& tab : undo.opened_tabs) {
        if (tab) {
          tab->Close();
          closed = true;
        }
      }
      return closed;
    }
    case SidebarTabListUndo::Kind::kTreeImport:
      for (size_t i = 0; i < undo.tree_imports; ++i) {
        const tab_tree::TabTreeStore::Result result =
            host->controller_->UndoLastMutation();
        if (result != tab_tree::TabTreeStore::Result::kOk) {
          static_cast<SidebarTreeViewDelegate*>(host)->OnMutationFailed(
              result);
          break;
        }
      }
      return true;
    case SidebarTabListUndo::Kind::kClosedTabs: {
      if (!host->tab_strip_model_ ||
          host->controller_->view_model().workspace_id() !=
              undo.workspace_id) {
        return false;
      }
      // A page that refused to close is still open and stays single.
      bool reopened = false;
      for (const SidebarTabListUndo::ClosedTab& closed : undo.closed_tabs) {
        if (closed.tab || !closed.url.is_valid()) {
          continue;
        }
        NavigateParams params(host->browser_, closed.url,
                              ui::PAGE_TRANSITION_AUTO_BOOKMARK);
        params.disposition = WindowOpenDisposition::kNewBackgroundTab;
        params.tabstrip_index =
            std::min(closed.index, host->tab_strip_model_->count());
        params.tabstrip_add_types |= AddTabTypes::ADD_FORCE_INDEX;
        ::Navigate(&params);
        reopened = true;
      }
      bool undone_remote = false;
      if (undo.undo_remote_tree_delete &&
          !host->controller_->is_search_projection_active()) {
        const auto result = host->controller_->UndoLastMutation();
        if (result == tab_tree::TabTreeStore::Result::kOk) {
          undone_remote = true;
        } else if (result != tab_tree::TabTreeStore::Result::kNothingToUndo) {
          static_cast<SidebarTreeViewDelegate*>(host)->OnMutationFailed(result);
        }
      }
      return reopened || undone_remote;
    }
  }
  return false;
}

bool SidebarTabListAccess::ShowDialog(BrowserSidebarHostView* host,
                                      std::unique_ptr<ui::DialogModel> dialog) {
  if (!host->GetWidget() || host->structure_dialog_widget_) {
    return false;
  }
  views::View* anchor = host->open_tabs_header_
                            ? host->open_tabs_header_.get()
                            : static_cast<views::View*>(host);
  // #59 K2: the question opens beside the header, towards the page.
  auto delegate = std::make_unique<views::BubbleDialogModelHost>(
      std::move(dialog), anchor,
      IsBrowserSidebarOnTrailingEdge(
          *host->browser_->GetProfile()->GetPrefs())
          ? views::BubbleBorder::RIGHT_CENTER
          : views::BubbleBorder::LEFT_CENTER);
  host->structure_dialog_widget_ = views::BubbleDialogDelegate::CreateBubble(
      delegate.get(),
      base::IgnoreArgs<views::Widget::ClosedReason>(
          base::BindOnce(&BrowserSidebarHostView::OnStructureDialogClosed,
                         host->weak_ptr_factory_.GetWeakPtr())));
  if (host->structure_dialog_widget_) {
    delegate.release();
    host->structure_dialog_widget_->Show();
  }
  return true;
}

void SidebarTabListAccess::InstallSiteGroups(BrowserSidebarHostView* host) {
  const base::WeakPtr<BrowserSidebarHostView> weak =
      host->weak_ptr_factory_.GetWeakPtr();
  SidebarSiteGroups::Host actions;
  actions.workspace = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        return host && host->controller_
                   ? host->controller_->view_model().workspace_id()
                   : std::optional<base::Uuid>();
      },
      weak);
  actions.refresh = base::BindRepeating(
      &BrowserSidebarHostView::ScheduleRuntimePresentationRefresh, weak,
      /*coalesce=*/false);
  actions.open_settings = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        if (host) {
          chrome::ShowSettingsSubPage(host->browser_.get(), "ahoi");
        }
      },
      weak);
  actions.close = base::BindRepeating(
      &BrowserSidebarHostView::CloseTemporaryTabs, weak);
  actions.show_dialog = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host,
         std::unique_ptr<ui::DialogModel> dialog) {
        if (host) {
          ShowDialog(host.get(), std::move(dialog));
        }
      },
      weak);
  host->site_groups_ = std::make_unique<SidebarSiteGroups>(
      host->open_tabs_container_, host->browser_->GetProfile(),
      std::move(actions));
  host->open_row_motion_ =
      std::make_unique<SidebarOpenRowMotion>(
          *host->open_tabs_container_,
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host,
                 const tabs::TabInterface* tab) {
                return host && host->session_bridge_
                           ? host->session_bridge_->FindSharedTreeNodeIdForTab(
                                 tab)
                           : std::nullopt;
              },
              weak));
}

bool SidebarTabListAccess::BeforeCloseAll(
    BrowserSidebarHostView* host,
    const std::vector<base::WeakPtr<tabs::TabInterface>>& tabs,
    const std::vector<base::Uuid>& remote_pages) {
  SidebarTabListState& state = StateFor(host);
  const bool confirmed = std::exchange(state.close_all_confirmed, false);
  const size_t total_count = tabs.size() + remote_pages.size();
  if (CloseAllNeedsConfirmation(total_count, confirmed)) {
    if (!host->GetWidget() || host->structure_dialog_widget_) {
      return false;
    }
    const base::WeakPtr<BrowserSidebarHostView> weak =
        host->weak_ptr_factory_.GetWeakPtr();
    const std::u16string count = base::NumberToString16(total_count);
    auto dialog =
        ui::DialogModel::Builder()
            .SetTitle(SidebarTabListText(
                u"Alle " + count + u" Tabs schließen?",
                u"Close all " + count + u" tabs?"))
            .AddParagraph(ui::DialogModelLabel(SidebarTabListText(
                u"Gespeicherte Tabs bleiben erhalten. Mit ⌘Z holst du die "
                u"Tabs zurück.",
                u"Saved tabs stay. Press ⌘Z to bring the tabs back.")))
            .AddOkButton(
                base::BindOnce(
                    [](base::WeakPtr<BrowserSidebarHostView> host,
                       std::vector<base::WeakPtr<tabs::TabInterface>> tabs,
                       std::vector<base::Uuid> remote_pages) {
                      // Leave the closing dialog first, then close the tabs.
                      base::SingleThreadTaskRunner::GetCurrentDefault()
                          ->PostTask(
                              FROM_HERE,
                              base::BindOnce(
                                  &SidebarTabListAccess::RunConfirmedCloseAll,
                                  host, std::move(tabs),
                                  std::move(remote_pages)));
                    },
                    weak, tabs, remote_pages),
                ui::DialogModel::Button::Params().SetLabel(SidebarTabListText(
                    u"Alle schließen", u"Close all")))
            .AddCancelButton(base::DoNothing())
            .Build();
    ShowDialog(host, std::move(dialog));
    return false;
  }
  if (tabs.empty()) {
    state.undo.reset();
    return true;
  }
  SidebarTabListUndo undo;
  undo.kind = SidebarTabListUndo::Kind::kClosedTabs;
  undo.tree_stamp = host->session_bridge_->GetLatestTreeUndo();
  undo.workspace_id = host->controller_->view_model().workspace_id();
  undo.recorded_at = base::TimeTicks::Now();
  for (const base::WeakPtr<tabs::TabInterface>& tab : tabs) {
    content::WebContents* contents = tab ? tab->GetContents() : nullptr;
    if (!contents || !host->tab_strip_model_) {
      continue;
    }
    undo.closed_tabs.push_back(
        {.tab = tab,
         .url = contents->GetLastCommittedURL().is_empty()
                    ? contents->GetVisibleURL()
                    : contents->GetLastCommittedURL(),
         .index = std::max(0, host->tab_strip_model_->GetIndexOfTab(tab.get()))});
  }
  std::ranges::sort(undo.closed_tabs, {}, &SidebarTabListUndo::ClosedTab::index);
  StateFor(host).undo = std::move(undo);
  return true;
}

void SidebarTabListAccess::RecordCloseAllRemoteDeleteUndo(
    BrowserSidebarHostView* host) {
  SidebarTabListState& state = StateFor(host);
  if (state.undo.has_value() &&
      state.undo->kind == SidebarTabListUndo::Kind::kClosedTabs) {
    state.undo->undo_remote_tree_delete = true;
    state.undo->tree_stamp = host->session_bridge_->GetLatestTreeUndo();
  }
}

void SidebarTabListAccess::RunConfirmedCloseAll(
    base::WeakPtr<BrowserSidebarHostView> host,
    std::vector<base::WeakPtr<tabs::TabInterface>> tabs,
    std::vector<base::Uuid> remote_pages) {
  if (!host) {
    return;
  }
  StateFor(host.get()).close_all_confirmed = true;
  host->CloseTemporaryTabs(std::move(tabs), std::move(remote_pages));
  // Never carry the answer over to a later "Close all".
  if (host) {
    StateFor(host.get()).close_all_confirmed = false;
  }
}

void SidebarTabListAccess::CloseAllVetoed(BrowserSidebarHostView* host) {
  SidebarTabListState& state = StateFor(host);
  if (state.undo.has_value() &&
      state.undo->kind == SidebarTabListUndo::Kind::kClosedTabs) {
    state.undo.reset();
  }
}

}  // namespace ahoi::sidebar
