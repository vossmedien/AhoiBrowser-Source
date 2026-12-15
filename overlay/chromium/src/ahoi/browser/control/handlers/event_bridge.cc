// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/event_bridge.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/split_actions.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/check.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/download/public/common/download_item.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"

namespace ahoi::control {

namespace {

// ACP spelling of the split orientation. The two values are exactly the
// `side_by_side`/`stacked` values of `split.create`/`split.layout`.
std::string_view LayoutName(split_tabs::SplitTabLayout layout) {
  switch (layout) {
    case split_tabs::SplitTabLayout::kSideBySide:
      return "side_by_side";
    case split_tabs::SplitTabLayout::kStacked:
      return "stacked";
  }
  return "side_by_side";
}

// Terminal state of a finished download.
std::string_view DownloadStateName(
    download::DownloadItem::DownloadState state) {
  switch (state) {
    case download::DownloadItem::COMPLETE:
      return "completed";
    case download::DownloadItem::CANCELLED:
      return "cancelled";
    case download::DownloadItem::INTERRUPTED:
      return "interrupted";
    case download::DownloadItem::IN_PROGRESS:
    case download::DownloadItem::MAX_DOWNLOAD_STATE:
      break;
  }
  return "in_progress";
}

// Membership test that never relies on an implicit string/string_view
// comparison.
bool ContainsName(const std::vector<std::string>& names,
                  std::string_view name) {
  return std::ranges::any_of(names, [name](const std::string& candidate) {
    return std::string_view(candidate) == name;
  });
}

// One string list for the `subscribed` result field.
base::ListValue ToList(const std::vector<std::string>& names) {
  base::ListValue list;
  for (const std::string& name : names) {
    list.Append(name);
  }
  return list;
}

}  // namespace

bool EventBridge::IsKnownEvent(std::string_view event) {
  return std::ranges::find(kKnownEvents, event) != std::end(kKnownEvents);
}

// Observes the primary page of one tab's WebContents. The object is owned by
// the window state and is erased when the tab leaves the strip or the bridge
// stops, so it never outlives its registration. A destroyed WebContents resets
// the back pointer; the entry is then collected with the next strip change or
// with Stop().
class EventBridge::TabContentsObserver : public content::WebContentsObserver {
 public:
  TabContentsObserver(EventBridge* bridge,
                      tabs::TabHandle tab_handle,
                      std::optional<base::Uuid> window_id,
                      content::WebContents* contents)
      : content::WebContentsObserver(contents),
        bridge_(bridge),
        tab_handle_(tab_handle),
        window_id_(std::move(window_id)) {}
  ~TabContentsObserver() override = default;

  TabContentsObserver(const TabContentsObserver&) = delete;
  TabContentsObserver& operator=(const TabContentsObserver&) = delete;

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (!bridge_ || !navigation) {
      return;
    }
    // Same-document navigations (pushState, fragment changes) commit too and
    // matter to an agent that follows a single-page app, so they are reported
    // with `sameDocument: true` instead of being dropped.
    if (!navigation->HasCommitted() || !navigation->IsInPrimaryMainFrame()) {
      return;
    }
    if (!navigation->IsSameDocument()) {
      page_errors_ = 0;
    }
    bridge_->OnNavigationCommitted(tab_handle_, window_id_, navigation);
  }

  void OnAudioStateChanged(bool audible) override {
    if (bridge_) {
      bridge_->OnTabAudibleChanged(tab_handle_, window_id_, audible);
    }
  }

  // Only error lines of the top frame's origin: a foreign frame's errors are
  // content the embedding page could not read either (Z7 frame rule).
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override {
    if (!bridge_ || log_level != blink::mojom::ConsoleMessageLevel::kError ||
        !source_frame || !web_contents() ||
        page_errors_ >= kMaxPageErrorsPerDocument) {
      return;
    }
    if (!source_frame->GetLastCommittedOrigin().IsSameOriginWith(
            web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin())) {
      return;
    }
    ++page_errors_;
    bridge_->OnTabPageError(tab_handle_, window_id_, message, source_id,
                            static_cast<int>(line_no));
  }

  void WebContentsDestroyed() override { bridge_ = nullptr; }

 private:
  raw_ptr<EventBridge> bridge_;
  const tabs::TabHandle tab_handle_;
  const std::optional<base::Uuid> window_id_;
  int page_errors_ = 0;
};

EventBridge::WindowState::WindowState() = default;
EventBridge::WindowState::WindowState(WindowState&&) = default;
EventBridge::WindowState& EventBridge::WindowState::operator=(WindowState&&) =
    default;
EventBridge::WindowState::~WindowState() = default;

EventBridge::EventBridge(RevisionSource revision_source)
    : revision_source_(std::move(revision_source)) {}

EventBridge::~EventBridge() {
  Stop();
}

bool EventBridge::Start(TabStripModel* tab_strip,
                        SessionBridge* session_bridge,
                        BrowserWindowInterface* browser) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!tab_strip || !session_bridge || !browser) {
    return false;
  }
  // The SessionBridge is the identity authority for every payload, and it
  // belongs to the regular profile: an off-the-record window would emit ids no
  // read tool produces, and binding to its shorter-lived profile would refuse
  // every regular window afterwards.
  Profile* profile = browser->GetProfile();
  if (!profile || profile->IsOffTheRecord()) {
    return false;
  }
  // One bridge serves exactly one profile: ids of two profiles would be
  // indistinguishable for a client of one control socket.
  if (profile_ && profile_ != profile) {
    return false;
  }
  // Already observed for this profile: nothing to attach, but the strip is
  // still covered, so the caller may keep its subscription.
  if (windows_.contains(tab_strip)) {
    return true;
  }

  if (!profile_) {
    profile_ = profile;
    workspace_service_ = WorkspaceServiceFactory::GetForProfile(profile_);
    if (workspace_service_) {
      workspace_observation_.Observe(workspace_service_);
    }
    extension_registry_ = ::extensions::ExtensionRegistry::Get(profile_);
    if (extension_registry_) {
      extension_observation_.Observe(extension_registry_);
    }
    // Safe here: Start() runs for an existing window, i.e. after the profile
    // finished initializing its download manager.
    download_manager_ = profile_->GetDownloadManager();
    if (download_manager_) {
      download_manager_->AddObserver(this);
    }
    StartWindowAndPowerSources();
  }
  if (!session_bridge_) {
    session_bridge_ = session_bridge;
  }

  WindowState state;
  state.window_id = session_bridge_->GetWindowId(browser);
  for (int index = 0; index < tab_strip->count(); ++index) {
    AttachContents(state, tab_strip->GetTabAtIndex(index));
  }
  windows_.emplace(tab_strip, std::move(state));
  tab_strip->AddObserver(this);
  return true;
}

void EventBridge::Stop() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  for (auto& [tab_strip, state] : windows_) {
    state.contents_observers.clear();
    tab_strip->RemoveObserver(this);
  }
  windows_.clear();

  StopWindowAndPowerSources();
  workspace_observation_.Reset();
  extension_observation_.Reset();
  workspace_service_ = nullptr;
  extension_registry_ = nullptr;

  for (const auto& entry : download_done_) {
    if (entry.first) {
      entry.first->RemoveObserver(this);
    }
  }
  download_done_.clear();
  if (download_manager_) {
    download_manager_->RemoveObserver(this);
    download_manager_ = nullptr;
  }

  profile_ = nullptr;
  session_bridge_ = nullptr;
  subscriptions_.clear();
}

ControlResult EventBridge::Subscribe(std::vector<std::string> events,
                                    Callback callback) {
  return Subscribe(std::move(events), EventSubscriptionOptions(),
                   std::move(callback));
}

ControlResult EventBridge::Subscribe(std::vector<std::string> events,
                                    EventSubscriptionOptions options,
                                    Callback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (events.empty()) {
    return ControlResult::Error("invalid_params", "events must not be empty");
  }
  if (callback.is_null()) {
    return ControlResult::Error("invalid_params", "callback must not be empty");
  }
  for (const std::string& event : events) {
    if (!IsKnownEvent(event)) {
      return ControlResult::Error("invalid_params", "unknown event: " + event);
    }
  }

  // Store the canonical contract order, so a result never depends on the order
  // a client sent and a repeated name cannot produce a duplicate entry.
  std::vector<std::string> names;
  for (std::string_view known : kKnownEvents) {
    if (ContainsName(events, known)) {
      names.emplace_back(known);
    }
  }

  Subscription subscription;
  subscription.id = ++next_subscription_id_;
  subscription.events = names;
  subscription.options = options;
  subscription.callback = std::move(callback);
  const SubscriptionId id = subscription.id;
  subscriptions_.push_back(std::move(subscription));

  base::DictValue value;
  value.Set("subscriptionId", static_cast<int>(id));
  value.Set("subscribed", ToList(names));
  return ControlResult::Success(std::move(value));
}

ControlResult EventBridge::Subscribe(std::string event, Callback callback) {
  return Subscribe(std::vector<std::string>{std::move(event)},
                   std::move(callback));
}

bool EventBridge::Unsubscribe(SubscriptionId id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (id == kNoSubscription) {
    return false;
  }
  const auto it = std::ranges::find(subscriptions_, id, &Subscription::id);
  if (it == subscriptions_.end()) {
    return false;
  }
  subscriptions_.erase(it);
  return true;
}

ControlResult EventBridge::Unsubscribe(SubscriptionId id,
                                       std::vector<std::string> events) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto it = std::ranges::find(subscriptions_, id, &Subscription::id);
  if (it == subscriptions_.end()) {
    return ControlResult::Error("not_found", "unknown subscription");
  }
  for (const std::string& event : events) {
    if (!IsKnownEvent(event)) {
      return ControlResult::Error("invalid_params", "unknown event: " + event);
    }
  }
  for (const std::string& event : events) {
    std::erase_if(it->events, [&event](const std::string& name) {
      return std::string_view(name) == event;
    });
  }
  // An empty list means "everything of this subscription", which is also what
  // the connection end needs; an empty subscription is dropped entirely.
  if (events.empty() || it->events.empty()) {
    subscriptions_.erase(it);
    base::DictValue value;
    value.Set("subscribed", base::ListValue());
    return ControlResult::Success(std::move(value));
  }

  base::DictValue value;
  value.Set("subscribed", ToList(it->events));
  return ControlResult::Success(std::move(value));
}

void EventBridge::AttachContents(WindowState& state, tabs::TabInterface* tab) {
  if (!tab) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return;
  }
  const auto existing = state.contents_observers.find(contents);
  if (existing != state.contents_observers.end()) {
    if (existing->second->web_contents()) {
      return;
    }
    // The entry belongs to an already destroyed WebContents whose address was
    // reused; drop it instead of silently skipping the new observer.
    state.contents_observers.erase(existing);
  }
  state.contents_observers.emplace(
      contents, std::make_unique<TabContentsObserver>(
                    this, tab->GetHandle(), state.window_id, contents));
}

void EventBridge::DetachContents(WindowState& state,
                                 content::WebContents* contents) {
  if (!contents) {
    return;
  }
  state.contents_observers.erase(contents);
}

void EventBridge::OnNavigationCommitted(
    tabs::TabHandle tab_handle,
    const std::optional<base::Uuid>& window_id,
    content::NavigationHandle* navigation) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!navigation) {
    return;
  }
  tabs::TabInterface* tab = tab_handle.Get();
  if (!tab || !session_bridge_) {
    return;
  }
  base::DictValue payload;
  if (window_id) {
    payload.Set("windowId", window_id->AsLowercaseString());
  }
  // The tab's committed URL and the navigation's URL agree here; the
  // navigation handle is the authority for this event.
  AddTabIdentity(payload, tab, /*contents=*/nullptr);
  payload.Set("url", navigation->GetURL().possibly_invalid_spec());
  payload.Set("sameDocument", navigation->IsSameDocument());
  Emit(kNavigationCommitted, std::move(payload));
}

void EventBridge::AddTabIdentity(base::DictValue& payload,
                                 const tabs::TabInterface* tab,
                                 content::WebContents* contents) const {
  DCHECK(session_bridge_);
  if (!tab || !session_bridge_) {
    return;
  }
  payload.Set("tabId", tab_actions::TabIdForTab(*session_bridge_, *tab));
  if (const std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    payload.Set("splitId", SplitIdToString(*split));
  }
  if (const std::optional<base::Uuid> workspace =
          session_bridge_->GetWorkspaceForTab(tab)) {
    payload.Set("workspaceId", workspace->AsLowercaseString());
  }
  if (!contents) {
    contents = tab->GetContents();
  }
  if (contents) {
    // The visible URL is the pending entry while a navigation is in flight, so
    // `tab.created` already names the URL the tab is opening; it equals the
    // committed URL whenever nothing is pending.
    payload.Set("url", contents->GetVisibleURL().possibly_invalid_spec());
  }
}

void EventBridge::AddWindowId(base::DictValue& payload,
                              const WindowState& state) const {
  if (state.window_id) {
    payload.Set("windowId", state.window_id->AsLowercaseString());
  }
}

void EventBridge::EmitTabCreated(const WindowState& state,
                                 tabs::TabInterface* tab,
                                 int index) {
  if (!tab || !session_bridge_) {
    return;
  }
  base::DictValue payload;
  AddTabIdentity(payload, tab, /*contents=*/nullptr);
  AddWindowId(payload, state);
  payload.Set("index", index);
  Emit(kTabCreated, std::move(payload));
}

void EventBridge::EmitTabClosed(
    const WindowState& state,
    const TabStripModelChange::RemovedTab& removed) {
  if (!session_bridge_) {
    return;
  }
  base::DictValue payload;
  AddTabIdentity(payload, removed.tab, removed.contents);
  AddWindowId(payload, state);
  payload.Set("index", removed.index);
  // A cross-window drag removes the tab from this strip but keeps it open in
  // the other one, so the client can tell a close from a move.
  payload.Set("stillOpen",
              !TabRemoveReasonUtils::WillDeleteTab(removed.remove_reason));
  Emit(kTabClosed, std::move(payload));
}

void EventBridge::OnTabStripModelChanged(
    TabStripModel* tab_strip,
    const TabStripModelChange& change,
    const TabStripSelectionChange& /*selection*/) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto it = windows_.find(tab_strip);
  if (it == windows_.end()) {
    return;
  }
  WindowState& state = it->second;

  switch (change.type()) {
    case TabStripModelChange::kInserted: {
      const TabStripModelChange::Insert* insert = change.GetInsert();
      if (!insert) {
        return;
      }
      for (const TabStripModelChange::ContentsWithIndex& entry :
           insert->contents) {
        AttachContents(state, entry.tab);
        EmitTabCreated(state, entry.tab, entry.index);
      }
      return;
    }
    case TabStripModelChange::kRemoved: {
      const TabStripModelChange::Remove* remove = change.GetRemove();
      if (!remove) {
        return;
      }
      for (const TabStripModelChange::RemovedTab& removed : remove->contents) {
        EmitTabClosed(state, removed);
        DetachContents(state, removed.contents);
        if (removed.tab) {
          DetachContents(state, removed.tab->GetContents());
        }
      }
      return;
    }
    case TabStripModelChange::kReplaced: {
      // Discard or prerender swap: the tab identity stays, only the observed
      // WebContents changes.
      const TabStripModelChange::Replace* replace = change.GetReplace();
      if (!replace) {
        return;
      }
      DetachContents(state, replace->old_contents);
      AttachContents(state, replace->tab);
      return;
    }
    case TabStripModelChange::kMoved:
    case TabStripModelChange::kSelectionOnly:
      return;
  }
}

void EventBridge::OnSplitTabChanged(const SplitTabChange& change) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TabStripModel* tab_strip = change.model;
  if (!tab_strip) {
    return;
  }
  const auto it = windows_.find(tab_strip);
  if (it == windows_.end()) {
    return;
  }
  const WindowState& state = it->second;
  if (!session_bridge_) {
    return;
  }

  // Each SplitTabChange getter DCHECKs its own type, so the delta is read only
  // after switching on `change.type`.
  // An added split carries its visual data on the change itself and a settled
  // resize carries the new values; every other change reads the model below.
  using ChangeType = SplitTabChange::Type;
  std::vector<tabs::TabInterface*> members;
  const split_tabs::SplitTabVisualData* visual_data = nullptr;
  switch (change.type) {
    case ChangeType::kVisualsChanged: {
      const SplitTabChange::VisualsChange* visuals = change.GetVisualsChange();
      // A drag-resize emits one intermediate visual change per mouse move;
      // only the settled result is a state change a client should see.
      if (visuals->is_intermediate()) {
        return;
      }
      visual_data = &visuals->new_visual_data();
      break;
    }
    case ChangeType::kAdded: {
      const SplitTabChange::AddedChange* added = change.GetAddedChange();
      for (const auto& entry : added->tabs()) {
        members.push_back(entry.first);
      }
      visual_data = &added->visual_data();
      break;
    }
    case ChangeType::kContentsChanged:
      for (const auto& entry : change.GetContentsChange()->new_tabs()) {
        members.push_back(entry.first);
      }
      break;
    case ChangeType::kRemoved:
      for (const auto& entry : change.GetRemovedChange()->tabs()) {
        members.push_back(entry.first);
      }
      break;
  }

  const split_tabs::SplitTabData* split =
      tab_strip->ContainsSplit(change.split_id)
          ? tab_strip->GetSplitData(change.split_id)
          : nullptr;
  if (members.empty() && split) {
    members = split->ListTabs();
  }

  base::DictValue payload;
  payload.Set("splitId", SplitIdToString(change.split_id));
  // A removed split no longer exists in this strip: it was dissolved, or its
  // panes moved to another window. `tab.list` then reports no `splitId`.
  payload.Set("dissolved", change.type == ChangeType::kRemoved);
  AddWindowId(payload, state);
  base::ListValue tab_ids;
  for (tabs::TabInterface* member : members) {
    if (!member) {
      continue;
    }
    tab_ids.Append(tab_actions::TabIdForTab(*session_bridge_, *member));
    if (!payload.contains("workspaceId")) {
      if (const std::optional<base::Uuid> workspace =
              session_bridge_->GetWorkspaceForTab(member)) {
        payload.Set("workspaceId", workspace->AsLowercaseString());
      }
    }
  }
  payload.Set("paneCount", static_cast<int>(tab_ids.size()));
  payload.Set("tabIds", std::move(tab_ids));

  if (!visual_data && split) {
    visual_data = split->visual_data();
  }
  if (visual_data) {
    payload.Set("layout", LayoutName(visual_data->split_layout()));
    base::ListValue ratios;
    ratios.Append(visual_data->split_ratio());
    ratios.Append(visual_data->secondary_split_ratio());
    payload.Set("ratios", std::move(ratios));
  }
  Emit(kSplitChanged, std::move(payload));
}

void EventBridge::OnTabStripModelDestroyed(TabStripModel* tab_strip) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The model unregisters its observers itself before it dies, so only the
  // per-window bookkeeping is dropped here.
  windows_.erase(tab_strip);
}

void EventBridge::OnActiveWorkspaceChanged(
    const base::Uuid& window_id,
    const std::optional<base::Uuid>& old_workspace_id,
    const std::optional<base::Uuid>& new_workspace_id,
    WorkspaceActivationSource /*source*/) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!new_workspace_id) {
    return;
  }
  const bool observed = std::ranges::any_of(
      windows_, [&window_id](const auto& entry) {
        return entry.second.window_id &&
               *entry.second.window_id == window_id;
      });
  if (!observed) {
    return;
  }

  base::DictValue payload;
  payload.Set("windowId", window_id.AsLowercaseString());
  payload.Set("workspaceId", new_workspace_id->AsLowercaseString());
  if (old_workspace_id) {
    payload.Set("previousWorkspaceId", old_workspace_id->AsLowercaseString());
  }
  Emit(kWorkspaceActivated, std::move(payload));
}

void EventBridge::OnExtensionInstalled(
    content::BrowserContext* browser_context,
    const ::extensions::Extension* extension,
    bool is_update) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!extension || !profile_ || browser_context != profile_.get()) {
    return;
  }
  base::DictValue payload;
  payload.Set("extensionId", extension->id());
  payload.Set("name", extension->name());
  payload.Set("version", extension->VersionString());
  payload.Set("isUpdate", is_update);
  Emit(kExtensionInstalled, std::move(payload));
}

void EventBridge::OnDownloadCreated(content::DownloadManager* manager,
                                   download::DownloadItem* item) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!item || manager != download_manager_.get() ||
      download_done_.contains(item)) {
    return;
  }
  download_done_.emplace(item, item->IsDone());
  item->AddObserver(this);
}

void EventBridge::ManagerGoingDown(content::DownloadManager* manager) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (manager != download_manager_.get()) {
    return;
  }
  for (const auto& entry : download_done_) {
    if (entry.first) {
      entry.first->RemoveObserver(this);
    }
  }
  download_done_.clear();
  download_manager_ = nullptr;
}

void EventBridge::OnDownloadUpdated(download::DownloadItem* item) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!item) {
    return;
  }
  const auto it = download_done_.find(item);
  if (it == download_done_.end() || it->second == item->IsDone()) {
    return;
  }
  it->second = item->IsDone();
  if (!it->second) {
    return;
  }

  base::DictValue payload;
  payload.Set("downloadId", base::NumberToString(item->GetId()));
  payload.Set("url", item->GetURL().possibly_invalid_spec());
  payload.Set("fileName",
              item->GetFileNameToReportUser().BaseName().AsUTF8Unsafe());
  payload.Set("bytes", static_cast<double>(item->GetReceivedBytes()));
  payload.Set("state", DownloadStateName(item->GetState()));
  Emit(kDownloadFinished, std::move(payload));
}

void EventBridge::OnDownloadRemoved(download::DownloadItem* item) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!item) {
    return;
  }
  if (download_done_.erase(item) > 0) {
    item->RemoveObserver(this);
  }
}

void EventBridge::OnDownloadDestroyed(download::DownloadItem* item) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!item) {
    return;
  }
  download_done_.erase(item);
}

}  // namespace ahoi::control
