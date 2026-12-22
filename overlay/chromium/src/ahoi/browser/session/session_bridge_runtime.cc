// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge_internal.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/tab_tree/shared_tab_target_policy.h"
#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi {

namespace {

constexpr base::TimeDelta kCommandPublishCoalesceDelay = base::Milliseconds(150);

GURL SanitizeCommandUrl(const GURL& url) {
  if (!url.is_valid() || url.is_empty()) {
    return GURL();
  }
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  return url.ReplaceComponents(replacements);
}

std::u16string SanitizeCommandTitle(std::u16string title,
                                    const GURL& original_url,
                                    const GURL& sanitized_url) {
  if ((original_url.has_username() || original_url.has_password()) &&
      title == base::UTF8ToUTF16(original_url.spec())) {
    return base::UTF8ToUTF16(sanitized_url.spec());
  }
  return title;
}

}  // namespace

size_t SessionBridge::tracked_window_count() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return windows_.size();
}

size_t SessionBridge::tracked_tab_count() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return runtime_tabs_.size();
}

void SessionBridge::TrackRuntimeTab(TabStripModel* model,
                                    tabs::TabInterface* tab,
                                    content::WebContents* contents) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !model || !tab || !contents ||
      !model_windows_.contains(model) || tab->GetProfile() != profile_) {
    return;
  }

  auto runtime_it = runtime_tabs_.find(tab);
  if (runtime_it != runtime_tabs_.end() &&
      runtime_it->second.tab.get() != tab) {
    // A detached tab may be destroyed before its posted retirement task. If a
    // later allocation reuses the same address first, discard the expired
    // state rather than attaching it to the unrelated new TabInterface.
    RemoveRuntimeTab(tab);
    runtime_it = runtime_tabs_.end();
  }
  if (runtime_it != runtime_tabs_.end()) {
    if (runtime_it->second.tab_strip_model != model) {
      RemoveTabFromLastActiveState(tab);
    }
    runtime_it->second.tab_strip_model = model;
    if (runtime_it->second.web_contents.get() != contents) {
      UpdateRuntimeTabContents(tab, runtime_it->second.web_contents.get(),
                               contents);
    } else {
      contents_tabs_.insert_or_assign(contents, runtime_it->second.tab);
    }
    ScheduleTreeNodeBinding(tab);
    return;
  }

  auto contents_it = contents_tabs_.find(contents);
  if (contents_it != contents_tabs_.end()) {
    tabs::TabInterface* existing_tab = contents_it->second.get();
    if (existing_tab && existing_tab != tab) {
      return;
    }
    contents_tabs_.erase(contents_it);
  }

  auto [inserted_it, inserted] = runtime_tabs_.try_emplace(tab);
  if (!inserted) {
    return;
  }
  RuntimeTabState& runtime = inserted_it->second;
  runtime.presence_id = base::Uuid::GenerateRandomV4();
  runtime.pending_node_id = base::Uuid::GenerateRandomV4();
  runtime.workspace_id = GetActiveWorkspaceForWindow(model_windows_.at(model));
  runtime.tab_strip_model = model;
  runtime.tab = tab->GetWeakPtr();
  runtime.web_contents = contents->GetWeakPtr();
  contents_tabs_.emplace(contents, runtime.tab);
  runtime.will_discard_contents_subscription =
      tab->RegisterWillDiscardContents(base::BindRepeating(
          &SessionBridge::OnTabWillDiscardContents, base::Unretained(this)));
  runtime.will_detach_subscription =
      tab->RegisterWillDetach(base::BindRepeating(
          &SessionBridge::OnTabWillDetach, base::Unretained(this)));
  runtime.did_insert_subscription = tab->RegisterDidInsert(base::BindRepeating(
      &SessionBridge::OnTabDidInsert, base::Unretained(this)));
  if (TabUIHelper* tab_ui_helper = TabUIHelper::From(tab)) {
    runtime.tab_ui_change_subscription =
        tab_ui_helper->AddTabUIChangeCallback(base::BindRepeating(
            &SessionBridge::OnTabUIChanged, base::Unretained(this), tab));
  }
  ScheduleTreeNodeBinding(tab);
  const GURL current_url = session_internal::GetRuntimeTabUrl(contents);
  runtime.last_observed_url = current_url;
  runtime.last_observed_title =
      session_internal::GetRuntimeTabTitle(tab, current_url);
  if (tab->IsActivated()) {
    runtime.last_activated_at = base::Time::Now();
  }
  PersistTabSessionMetadata(tab);
}

void SessionBridge::RemoveRuntimeTab(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto runtime_it = runtime_tabs_.find(tab);
  if (runtime_it == runtime_tabs_.end()) {
    return;
  }
  RuntimeTabState& runtime = runtime_it->second;
  RemoveTabFromLastActiveState(tab);
  if (runtime.node_id.has_value()) {
    auto node_it = node_tabs_.find(*runtime.node_id);
    if (node_it != node_tabs_.end() &&
        (!node_it->second || node_it->second.get() == tab)) {
      node_tabs_.erase(node_it);
    }
  }
  for (auto contents_it = contents_tabs_.begin();
       contents_it != contents_tabs_.end();) {
    tabs::TabInterface* mapped_tab = contents_it->second.get();
    if (!mapped_tab || mapped_tab == tab) {
      contents_it = contents_tabs_.erase(contents_it);
    } else {
      ++contents_it;
    }
  }
  runtime_tabs_.erase(runtime_it);
  ScheduleCommandItemsPublish();
}

void SessionBridge::ScheduleTemporaryPageClose(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto found = runtime_tabs_.find(tab);
  if (shutting_down_ || browser_shutdown::IsTryingToQuit() ||
      found == runtime_tabs_.end() || !found->second.is_temporary ||
      !found->second.node_id || !found->second.tab_strip_model ||
      found->second.tab_strip_model->closing_all()) {
    return;
  }
  const auto node_id = *found->second.node_id;
  if (tab_tree_store_ && tab_tree_store_->IsNodeArchived(node_id)) {
    return;
  }
  if (!pending_temporary_closes_.insert(node_id).second) {
    return;
  }
  // No SQLite reads/writes inside Chromium's native tab-mutation scope.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SessionBridge::DeleteClosedTemporaryPage,
                                weak_ptr_factory_.GetWeakPtr(), node_id));
}

void SessionBridge::DeleteClosedTemporaryPage(const base::Uuid& node_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!pending_temporary_closes_.erase(node_id) || !is_ready() ||
      FindTabByTreeNodeId(node_id) ||
      tab_tree_store_->IsNodeArchived(node_id)) {
    return;
  }
  const auto result =
      tab_tree_store_->DeleteTemporaryPage(node_id, base::Time::Now());
  if (result != tab_tree::TabTreeStore::Result::kOk &&
      result != tab_tree::TabTreeStore::Result::kNotFound) {
    LOG(ERROR) << "Ahoi temporary-page close could not be persisted";
  }
}

void SessionBridge::EnsureTreeNodeForTab(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !tab_tree_store_ || !workspace_service_ || !tab) {
    return;
  }

  auto runtime_it = runtime_tabs_.find(tab);
  if (runtime_it == runtime_tabs_.end() ||
      runtime_it->second.node_id.has_value() ||
      runtime_it->second.shared_binding_invalidated ||
      runtime_it->second.closing_with_deleted_workspace ||
      !runtime_it->second.tab_strip_model || !runtime_it->second.web_contents) {
    return;
  }
  TabStripModel* model = runtime_it->second.tab_strip_model;
  auto window_it = model_windows_.find(model);
  if (window_it == model_windows_.end()) {
    return;
  }

  // A restored tab already carries its persisted workspace. Never replace it
  // with the currently active workspace merely because URL matching runs on a
  // later task after native insertion.
  std::optional<base::Uuid> workspace_id = runtime_it->second.workspace_id;
  if (!workspace_id.has_value() || !WorkspaceExists(*workspace_id)) {
    workspace_id = GetActiveWorkspaceForWindow(window_it->second);
  }
  if (!workspace_id.has_value() &&
      !workspace_service_->ordered_workspaces().empty()) {
    workspace_id = workspace_service_->ordered_workspaces().front().id;
  }
  if (!workspace_id.has_value()) {
    return;
  }
  if (runtime_it->second.workspace_id != workspace_id) {
    RemoveTabFromLastActiveState(tab);
    runtime_it->second.workspace_id = *workspace_id;
  }
  if (tab->IsActivated()) {
    UpdateLastActiveTab(model, tab);
  }

  // Only explicit tree activation or restored metadata binds an existing page.
  // A separately opened URL remains a distinct temporary tab, even when a saved
  // page with the same URL exists in this workspace.
  CreateTemporaryNodeForTab(tab);
}

void SessionBridge::CreateTemporaryNodeForTab(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto found = runtime_tabs_.find(tab);
  if (!is_ready() || found == runtime_tabs_.end() || found->second.node_id ||
      found->second.shared_binding_invalidated || !found->second.workspace_id ||
      !found->second.web_contents || !found->second.tab_strip_model) {
    return;
  }
  const auto weak_tab = found->second.tab;
  const GURL url =
      session_internal::GetRuntimeTabUrl(found->second.web_contents.get());
  const bool new_tab = url == GURL(chrome::kChromeUINewTabURL) ||
                       url == GURL(chrome::kChromeUINewTabPageURL);
  const auto target = tab_tree::DescribeNativeSharedTabTarget(
      new_tab ? GURL() : url,
      new_tab ? tab_tree::NativeSharedTabParticipation::kExplicitEmptyTemporary
              : tab_tree::NativeSharedTabParticipation::kNormal);
  if (!target) {
    return;
  }
  std::vector<tab_tree::TreeNode> siblings;
  if (tab_tree_store_->GetChildren(*found->second.workspace_id, std::nullopt,
                                   &siblings) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return;
  }
  const auto now = base::Time::Now();
  tab_tree::TreeNode node{
      .id = found->second.pending_node_id.is_valid()
                ? found->second.pending_node_id
                : base::Uuid::GenerateRandomV4(),
      .workspace_id = *found->second.workspace_id,
      .type = tab_tree::TreeNodeType::kSavedPage,
      .title = session_internal::GetRuntimeTabTitle(tab, url),
      .url = url,
      .sort_key = siblings.empty() ? "@"
                                   : session_internal::SortKeyAfter(
                                         siblings.back().sort_key),
      .created_at = now,
      .modified_at = now,
      .is_temporary = true,
      .target_kind = target->kind,
      .local_scheme = target->local_scheme};
  if (tab_tree_store_->CreateTemporaryPage(node) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return;
  }
  if (!weak_tab || !BindTreeNodeToTab(node, weak_tab.get())) {
    std::ignore =
        tab_tree_store_->DeleteTemporaryPage(node.id, base::Time::Now());
  }
}

void SessionBridge::ScheduleTreeNodeBinding(tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !tab) {
    return;
  }
  // Tab insertion runs inside Chromium's no-blocking mutation scope. The
  // durable tree currently uses an in-memory SQLite index, so even a read must
  // be deferred until that mutation stack has unwound. A newly opened tab is
  // intentionally left temporary when no matching saved page exists.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<SessionBridge> bridge,
                        base::WeakPtr<tabs::TabInterface> weak_tab) {
                       if (bridge && weak_tab) {
                         bridge->EnsureTreeNodeForTab(weak_tab.get());
                       }
                     },
                     weak_ptr_factory_.GetWeakPtr(), tab->GetWeakPtr()));
}

void SessionBridge::ScheduleCommandItemsPublish() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !command_service_ || !workspace_service_) {
    return;
  }
  command_publish_timer_.Start(
      FROM_HERE, kCommandPublishCoalesceDelay,
      base::BindOnce(&SessionBridge::PublishCommandItems,
                     weak_ptr_factory_.GetWeakPtr()));
}

void SessionBridge::FlushPendingCommandItems() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (command_publish_timer_.IsRunning()) {
    PublishCommandItems();
  }
}

void SessionBridge::PublishOpenTabCommandItems() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (shutting_down_ || !command_service_ || !workspace_service_) {
    return;
  }

  std::vector<CommandItem> open_tabs;
  open_tabs.reserve(runtime_tabs_.size());
  for (auto& entry : runtime_tabs_) {
    RuntimeTabState& runtime = entry.second;
    tabs::TabInterface* tab = runtime.tab.get();
    content::WebContents* contents = runtime.web_contents.get();
    if (!tab || !contents) {
      continue;
    }
    const GURL original_url = session_internal::GetRuntimeTabUrl(contents);
    const GURL url = SanitizeCommandUrl(original_url);
    if (!url.is_valid() || url.is_empty()) {
      continue;
    }
    const bool active = tab->IsActivated();
    if (active && runtime.last_activated_at.is_null()) {
      runtime.last_activated_at = base::Time::Now();
    }
    open_tabs.push_back({
        .type = CommandItemType::kOpenTab,
        .stable_id =
            runtime.node_id.has_value()
                ? runtime.node_id->AsLowercaseString()
                : base::StrCat({"runtime:", base::NumberToString(
                                                tab->GetHandle().raw_value())}),
        .title = SanitizeCommandTitle(
            session_internal::GetRuntimeTabTitle(tab, original_url),
            original_url, url),
        .secondary_text = base::UTF8ToUTF16(url.spec()),
        .keywords = {base::UTF8ToUTF16(url.spec())},
        .url = url,
        .priority = active ? 300 : 200,
        .last_used = active ? runtime.last_activated_at : base::Time(),
        .sleeping = contents->WasDiscarded(),
    });
  }
  CHECK(command_service_->ReplaceItems(CommandItemType::kOpenTab,
                                       std::move(open_tabs)));
}

void SessionBridge::PublishCommandItems() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  command_publish_timer_.Stop();
  if (shutting_down_ || !command_service_ || !workspace_service_) {
    return;
  }

  PublishOpenTabCommandItems();

  // Saved pages remain command-bar destinations even when no live Chromium tab
  // is bound to them. Walk the durable tree iteratively so unlimited nesting
  // does not translate into an unbounded C++ call stack.
  struct PendingParent {
    base::Uuid workspace_id;
    std::optional<base::Uuid> parent_id;
    std::u16string path;
  };
  std::vector<CommandItem> saved_pages;
  std::vector<CommandItem> folders;
  std::vector<PendingParent> pending_parents;
  for (const tab_tree::Workspace& workspace :
       workspace_service_->ordered_workspaces()) {
    pending_parents.push_back({.workspace_id = workspace.id,
                               .parent_id = std::nullopt,
                               .path = workspace.name});
  }
  bool tree_read_succeeded = true;
  while (!pending_parents.empty() && tree_read_succeeded) {
    PendingParent pending = std::move(pending_parents.back());
    pending_parents.pop_back();
    std::vector<tab_tree::TreeNode> children;
    if (tab_tree_store_->GetChildren(pending.workspace_id, pending.parent_id,
                                     &children) !=
        tab_tree::TabTreeStore::Result::kOk) {
      tree_read_succeeded = false;
      break;
    }
    for (const tab_tree::TreeNode& node : children) {
      std::u16string node_path = pending.path;
      if (!node_path.empty()) {
        node_path.append(u" / ");
      }
      node_path.append(node.title);
      if (node.type == tab_tree::TreeNodeType::kFolder) {
        folders.push_back({
            .type = CommandItemType::kFolder,
            .stable_id = node.id.AsLowercaseString(),
            .title = node.title,
            .secondary_text = node_path,
            .keywords = {node_path, pending.path},
            .priority = 110,
            .last_used = node.modified_at,
        });
        pending_parents.push_back({.workspace_id = pending.workspace_id,
                                   .parent_id = node.id,
                                   .path = std::move(node_path)});
        continue;
      }
      // A running saved page is already represented by the open-tab item
      // above using the same durable UUID. Publishing it again as a saved-page
      // item creates two visually identical Cmd+T results for one tab.
      if (FindTabByTreeNodeId(node.id)) {
        continue;
      }
      if (!node.url.is_valid() || node.url.is_empty()) {
        continue;
      }
      const GURL sanitized_url = SanitizeCommandUrl(node.url);
      if (!sanitized_url.is_valid() || sanitized_url.is_empty()) {
        continue;
      }
      const std::u16string url = base::UTF8ToUTF16(sanitized_url.spec());
      const std::u16string title =
          SanitizeCommandTitle(node.title, node.url, sanitized_url);
      std::u16string safe_node_path = pending.path;
      if (!safe_node_path.empty()) {
        safe_node_path.append(u" / ");
      }
      safe_node_path.append(title);
      saved_pages.push_back({
          .type = CommandItemType::kSavedPage,
          .stable_id = node.id.AsLowercaseString(),
          .title = title,
          .secondary_text = url,
          .keywords = {url, std::move(safe_node_path)},
          .url = sanitized_url,
          .priority = 120,
          .last_used = node.modified_at,
      });
    }
  }
  if (tree_read_succeeded) {
    CHECK(command_service_->ReplaceItems(CommandItemType::kSavedPage,
                                         std::move(saved_pages)));
    CHECK(command_service_->ReplaceItems(CommandItemType::kFolder,
                                         std::move(folders)));
  } else {
    command_service_->ClearItems(CommandItemType::kSavedPage);
    command_service_->ClearItems(CommandItemType::kFolder);
  }

  std::vector<CommandItem> workspaces;
  workspaces.reserve(workspace_service_->ordered_workspaces().size());
  std::set<base::Uuid> listed;
  for (const tab_tree::Workspace& workspace :
       workspace_service_->ordered_workspaces()) {
    listed.insert(workspace.id);
    workspaces.push_back({
        .type = CommandItemType::kWorkspace,
        .stable_id = workspace.id.AsLowercaseString(),
        .title = workspace.name,
        .priority = 100,
    });
  }
  // ADR 0011 step 2 (handoff 054): the command bar reaches every Profile's
  // Workspaces. Choosing one of another Profile hands the window over
  // through the sidebar's shared switcher (SwitchWorkspace).
  // ADR 0015 (V6-AK6): one item per linked Workspace, naming its Profile.
  for (const session::OpenableLinkedWorkspace& item :
       session::GetOpenableLinkedWorkspaces()) {
    if (listed.insert(item.workspace.workspace_id).second) {
      workspaces.push_back({
          .type = CommandItemType::kWorkspace,
          .stable_id = item.workspace.workspace_id.AsLowercaseString(),
          .title = item.workspace.name,
          .secondary_text = session::WorkspaceProfileLine(
              session::WorkspaceLevel::kSeparated, item.profile_name,
              /*german=*/true),
          .priority = 100,
      });
    }
  }
  Profile* main_profile = session::GetLoadedMainProfile();
  if (main_profile && main_profile != profile_) {
    if (WorkspaceService* main_workspaces =
            WorkspaceServiceFactory::GetForProfile(main_profile)) {
      for (const tab_tree::Workspace& workspace :
           main_workspaces->ordered_workspaces()) {
        if (listed.insert(workspace.id).second) {
          workspaces.push_back({
              .type = CommandItemType::kWorkspace,
              .stable_id = workspace.id.AsLowercaseString(),
              .title = workspace.name,
              .priority = 100,
          });
        }
      }
    }
  }
  CHECK(command_service_->ReplaceItems(CommandItemType::kWorkspace,
                                       std::move(workspaces)));
}

bool SessionBridge::CloseTabForNodeOnce(const base::Uuid& node_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::erase_if(closing_node_tabs_,
                [](const auto& entry) { return !entry.second; });
  tabs::TabInterface* const tab = FindTabByTreeNodeId(node_id);
  if (!tab) {
    return false;
  }
  const auto pending = closing_node_tabs_.find(node_id);
  if (pending != closing_node_tabs_.end() && pending->second.get() == tab) {
    return true;
  }
  closing_node_tabs_[node_id] = tab->GetWeakPtr();
  tab->Close();
  return true;
}

}  // namespace ahoi
