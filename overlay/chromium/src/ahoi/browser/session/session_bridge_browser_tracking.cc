// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <map>
#include <variant>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/extensions/tab_group_sidebar_adapter.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/linked_profile_runtime.h"
#include "ahoi/browser/session/native_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_internal.h"
#include "ahoi/browser/session/workspace_structure_controller.h"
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
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi {

bool SessionBridge::ShouldTrackBrowser(
    const BrowserWindowInterface* browser) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return !shutting_down_ && profile_ && browser &&
         browser->GetProfile() == profile_ &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         !browser->IsDeleteScheduled() && browser->GetTabStripModel();
}

void SessionBridge::TrackBrowser(BrowserWindowInterface* browser) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!ShouldTrackBrowser(browser) || windows_.contains(browser)) {
    return;
  }

  TabStripModel* model = browser->GetTabStripModel();
  if (model_windows_.contains(model)) {
    return;
  }

  base::Uuid window_id;
  do {
    window_id = base::Uuid::GenerateRandomV4();
  } while (!window_id.is_valid() || id_windows_.contains(window_id));

  windows_.emplace(
      browser, WindowState{.window_id = window_id, .tab_strip_model = model});
  id_windows_.emplace(window_id, browser);
  model_windows_.emplace(model, browser);
  model->AddObserver(this);

  if (workspace_service_ && !workspace_service_->ordered_workspaces().empty()) {
    VLOG(1) << "Ahoi track window: first Workspace until restore metadata";
    CHECK(workspace_service_->SetActiveWorkspace(
        window_id, workspace_service_->ordered_workspaces().front().id,
        WorkspaceActivationSource::kDataReconciliation));
  }

  for (tabs::TabInterface* tab : *model) {
    TrackRuntimeTab(model, tab, tab->GetContents());
  }
  tab_group_sidebar_adapters_.emplace(
      model, std::make_unique<extensions::TabGroupSidebarAdapter>(
                 *this, *browser, base::BindRepeating(
                     [](SessionBridge* bridge) {
                       bridge->runtime_presentation_changed_callbacks_.Notify();
                     }, base::Unretained(this))));
  // BrowserCollection observers have no contractual order; defer initial write.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<SessionBridge> bridge,
                        base::WeakPtr<BrowserWindowInterface> weak_browser) {
                       if (bridge && weak_browser) {
                         bridge->PersistWindowSessionMetadata(weak_browser.get());
                       }
                     },
                     weak_ptr_factory_.GetWeakPtr(), browser->GetWeakPtr()));
  ScheduleCommandItemsPublish();
}

void SessionBridge::UntrackBrowser(BrowserWindowInterface* browser,
                                   bool tab_strip_model_destroyed) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto window_it = windows_.find(browser);
  if (window_it == windows_.end()) {
    return;
  }

  const base::Uuid window_id = window_it->second.window_id;
  TabStripModel* model = window_it->second.tab_strip_model;
  tab_group_sidebar_adapters_.erase(model);
  if (model && !tab_strip_model_destroyed) {
    model->RemoveObserver(this);
  }

  std::vector<tabs::TabInterface*> tabs_to_remove;
  for (const auto& [tab, runtime] : runtime_tabs_) {
    if (runtime.tab_strip_model == model) {
      tabs_to_remove.push_back(tab);
    }
  }
  for (tabs::TabInterface* tab : tabs_to_remove) {
    RemoveRuntimeTab(tab);
  }

  if (workspace_service_) {
    workspace_service_->ForgetWindow(window_id);
  }
  std::erase_if(pending_temporary_tab_order_sync_,
                [&](const auto& entry) { return entry.first.first == window_id; });
  model_windows_.erase(model);
  id_windows_.erase(window_id);
  windows_.erase(window_it);
  ScheduleCommandItemsPublish();
}

}  // namespace ahoi
