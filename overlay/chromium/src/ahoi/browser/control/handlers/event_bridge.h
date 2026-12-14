// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_EVENT_BRIDGE_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_EVENT_BRIDGE_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/control_types.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/power_monitor/power_observer.h"
#include "base/scoped_observation.h"
#include "base/sequence_checker.h"
#include "base/uuid.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/download/public/common/download_item.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/web_contents_observer.h"
#include "extensions/browser/extension_registry_observer.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"

class BrowserCollection;
class BrowserWindowInterface;
class Profile;
class TabStripModel;

namespace ahoi {

class SessionBridge;

}  // namespace ahoi

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

namespace extensions {
class Extension;
class ExtensionRegistry;
}  // namespace extensions

namespace ahoi::control {

// Translates browser state changes into ACP/1 notifications for
// `events.subscribe` (design 2026-10-29, WP-06, AC-28 … AC-30).
//
// The bridge owns observers only. It keeps no copy of the browser state: every
// payload is read from the object that caused the change (TabStripModel,
// SessionBridge, WorkspaceService, ExtensionRegistry, DownloadManager), so the
// control surface stays one source of truth. Every notification has the shape
//   {"event": <name>, "revision": <N>, "payload": {…}}
// and is delivered as a JSON-RPC notification whose method is the event name.
// `revision` is asked from the caller's revision source on every emission; the
// bridge never invents a revision.
//
// Ids are the ones `tab.list` publishes and every action accepts: `tabId` from
// `tab_actions::TabIdForTab()`, `splitId` from `SplitIdToString()`,
// `workspaceId` and `windowId` as `base::Uuid` strings. The encoding lives in
// those helpers, so an id from an event can be fed straight back into
// `tab.*`/`split.*`. A payload omits an id the bridge cannot resolve:
// `workspaceId` for a page outside the Ahoi tree and `windowId` for a window
// the SessionBridge does not track. `url` is the tab's visible URL, i.e. the
// pending entry while a navigation is in flight, so `tab.created` already names
// the URL the tab opens and `navigation.committed` confirms it.
//
// Threading: everything runs on the UI thread. Start() may be called once per
// window, so one bridge serves every window of one profile; calling it again
// for the same window attaches nothing and reports the strip as observed.
// Stop() detaches every observer, drops every subscription and is also run by
// the destructor.
//
// Subscription lifetime (AC-29, AC-30): a subscription is in-memory only. It
// ends with Unsubscribe(), with Stop() and with the process. Events are never
// queued for a client: the connection owner must Unsubscribe() every handle of
// a closed connection, so a dropped connection cannot keep a subscription
// alive.
//
// BUILD: the owning source_set needs `//base`, `//components/download`,
// `//components/split_tabs`, `//components/tabs:public`,
// `//chrome/browser/ui/tabs:tab_strip`, `//chrome/browser/ui/browser_window`,
// `//extensions/browser`, `//ahoi/browser/session` and the control sources.
//
// Z8 (#84) adds window, pin, media, page-error and system events
// (event_bridge_sources.cc) and two delivery rules per subscription:
//   - an event of a private (off-the-record) window reaches a subscriber only
//     when its token holds `read_private`;
//   - `url` and `sourceUrl` lose query, fragment and credentials unless the
//     subscriber asked for full URLs (`fullUrls`, recorded in the audit).
class EventBridge : public TabStripModelObserver,
                    public BrowserCollectionObserver,
                    public base::PowerSuspendObserver,
                    public WorkspaceServiceObserver,
                    public extensions::ExtensionRegistryObserver,
                    public content::DownloadManager::Observer,
                    public download::DownloadItem::Observer {
 public:
  // Delivers one notification to one subscriber. Callbacks run synchronously
  // on the UI thread and must not block.
  using Callback = base::RepeatingCallback<void(const Notification&)>;
  using RevisionSource = base::RepeatingCallback<Revision()>;

  // Handle of one subscription. 0 never names a subscription and ids are never
  // reused within one bridge lifetime.
  using SubscriptionId = int;
  static constexpr SubscriptionId kNoSubscription = 0;

  // The seven event names of the design contract. Each one is mirrored by
  // `events.subscribe` in schemas/control-tools.json.
  static constexpr char kTabCreated[] = "tab.created";
  static constexpr char kTabClosed[] = "tab.closed";
  static constexpr char kWorkspaceActivated[] = "workspace.activated";
  static constexpr char kSplitChanged[] = "split.changed";
  static constexpr char kNavigationCommitted[] = "navigation.committed";
  static constexpr char kDownloadFinished[] = "download.finished";
  static constexpr char kExtensionInstalled[] = "extension.installed";
  // Z8.
  static constexpr char kTabPinned[] = "tab.pinned";
  static constexpr char kWindowOpened[] = "window.opened";
  static constexpr char kWindowClosed[] = "window.closed";
  static constexpr char kMediaStarted[] = "media.started";
  static constexpr char kMediaStopped[] = "media.stopped";
  static constexpr char kPageError[] = "page.error";
  static constexpr char kSystemSuspended[] = "system.suspended";
  static constexpr char kSystemResumed[] = "system.resumed";

  // A page that throws in a loop must not flood a subscriber: at most this
  // many `page.error` events per document of one tab.
  static constexpr int kMaxPageErrorsPerDocument = 20;

  // All known names in contract order.
  static constexpr std::string_view kKnownEvents[] = {
      kTabCreated,
      kTabClosed,
      kWorkspaceActivated,
      kSplitChanged,
      kNavigationCommitted,
      kDownloadFinished,
      kExtensionInstalled,
      kTabPinned,
      kWindowOpened,
      kWindowClosed,
      kMediaStarted,
      kMediaStopped,
      kPageError,
      kSystemSuspended,
      kSystemResumed,
  };

  static bool IsKnownEvent(std::string_view event);

  // `revision_source` may be empty; notifications then carry
  // `kInitialRevision`. The ControlServer owns the profile revision, so the
  // bridge never counts revisions itself.
  explicit EventBridge(RevisionSource revision_source = RevisionSource());
  ~EventBridge() override;

  EventBridge(const EventBridge&) = delete;
  EventBridge& operator=(const EventBridge&) = delete;

  // Starts observing one window: its TabStripModel (tab.created/closed,
  // split.changed), every current and future WebContents of that strip
  // (navigation.committed) and — on the first call — the profile services
  // reachable through `browser` (workspace.activated, download.finished,
  // extension.installed).
  //
  // `session_bridge` is the identity authority: it supplies `tabId`,
  // `workspaceId` and `windowId`. A call without it, or for a window of another
  // profile than the already observed one, is refused rather than served with
  // ids no read tool would produce; off-the-record windows therefore stay
  // unobserved.
  //
  // Returns true when the strip is observed after the call: it was attached
  // now, or it is already observed for this profile (the repeated call for the
  // same window stays a no-op). Returns false when this bridge does not observe
  // the strip: no strip, no profile, or a window of another profile. A caller
  // must not answer success for a window whose Start() returned false, because
  // no event of that window would ever reach the subscriber.
  bool Start(TabStripModel* tab_strip,
             SessionBridge* session_bridge,
             BrowserWindowInterface* browser);

  // Stops observing and drops every subscription. Safe to call repeatedly and
  // from the destructor; a stopped bridge never emits.
  void Stop();

  bool is_started() const { return profile_ != nullptr; }

  // Implements `events.subscribe`: subscribes `callback` to every name in
  // `events` and answers
  //   {"subscriptionId": <int>, "subscribed": [<name>, …]}.
  // Names are stored and reported in contract order without duplicates. An
  // empty list, an unknown name or an empty callback is rejected with
  // `invalid_params` and registers nothing, so a rejected call leaves the
  // subscriber set unchanged.
  ControlResult Subscribe(std::vector<std::string> events, Callback callback);

  // Same, with the delivery rules of this subscriber (see the class comment).
  // The two-argument form subscribes with the defaults: no private windows,
  // URLs without query.
  ControlResult Subscribe(std::vector<std::string> events,
                          EventSubscriptionOptions options,
                          Callback callback);

  // One-name form of the same call, kept as the primitive the layer is built
  // from: same result shape with a single entry in `subscribed`.
  ControlResult Subscribe(std::string event, Callback callback);

  // Drops every name of one subscription. Returns false for an unknown or
  // already removed handle. No event is delivered for the handle after this
  // returns (AC-29).
  bool Unsubscribe(SubscriptionId id);

  // Implements `events.unsubscribe`: drops the listed names from one
  // subscription and answers `{"subscribed": [<remaining names>]}`. An empty
  // `events` list drops the whole subscription, which is also what the
  // connection end does. An unknown handle is `not_found`.
  ControlResult Unsubscribe(SubscriptionId id, std::vector<std::string> events);

  size_t subscription_count() const { return subscriptions_.size(); }

  // Binds the profile whose windows count as this bridge's own, without
  // observing a strip, so the private-window rule is testable without a
  // browser (#84 K4). Start() does the same for a real window.
  void BindProfileForTesting(Profile* profile) { profile_ = profile; }
  size_t observed_window_count() const { return windows_.size(); }

 private:
  class TabContentsObserver;

  // One started window. The map key is its TabStripModel; `window_id` is the
  // durable SessionBridge identity, so payloads never hold a raw
  // BrowserWindowInterface pointer.
  struct WindowState {
    WindowState();
    WindowState(WindowState&&);
    WindowState& operator=(WindowState&&);
    ~WindowState();

    std::optional<base::Uuid> window_id;
    std::map<content::WebContents*, std::unique_ptr<TabContentsObserver>>
        contents_observers;
  };

  struct Subscription {
    SubscriptionId id = kNoSubscription;
    // Contract order, no duplicates.
    std::vector<std::string> events;
    EventSubscriptionOptions options;
    Callback callback;
  };

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* tab_strip,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection)
      override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;

  // BrowserCollectionObserver: windows of this profile (regular windows are
  // observed from now on) and of its off-the-record child (private).
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

  // base::PowerSuspendObserver:
  void OnSuspend() override;
  void OnResume() override;

  // WorkspaceServiceObserver:
  // A changed workspace list is read on demand through `workspace.list`; the
  // event contract has no push for it, so only activations are forwarded.
  void OnWorkspaceListChanged() override {}
  void OnActiveWorkspaceChanged(
      const base::Uuid& window_id,
      const std::optional<base::Uuid>& old_workspace_id,
      const std::optional<base::Uuid>& new_workspace_id,
      WorkspaceActivationSource source) override;

  // extensions::ExtensionRegistryObserver:
  void OnExtensionInstalled(content::BrowserContext* browser_context,
                            const extensions::Extension* extension,
                            bool is_update) override;

  // content::DownloadManager::Observer:
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // download::DownloadItem::Observer:
  void OnDownloadUpdated(download::DownloadItem* item) override;
  void OnDownloadRemoved(download::DownloadItem* item) override;
  void OnDownloadDestroyed(download::DownloadItem* item) override;

  // Attaches/detaches the navigation observer of one tab's WebContents.
  void AttachContents(WindowState& state, tabs::TabInterface* tab);
  void DetachContents(WindowState& state, content::WebContents* contents);

  // Profile-wide Z8 sources, attached with the first Start() and detached by
  // Stop().
  void StartWindowAndPowerSources();
  void StopWindowAndPowerSources();
  // nullopt: not a window of this profile; true: a private window of it.
  std::optional<bool> ClassifyWindow(BrowserWindowInterface* browser) const;
  void EmitWindowEvent(std::string_view event, BrowserWindowInterface* browser);

  // Called by TabContentsObserver when the tab starts or stops playing audio.
  void OnTabAudioChanged(tabs::TabHandle tab_handle,
                         const std::optional<base::Uuid>& window_id,
                         bool audible);
  // Called by TabContentsObserver for an error-level console line of the
  // top frame's origin (uncaught exceptions arrive the same way).
  void OnTabPageError(tabs::TabHandle tab_handle,
                      const std::optional<base::Uuid>& window_id,
                      const std::u16string& message,
                      const std::u16string& source,
                      int line);

  // Called by TabContentsObserver for a committed navigation.
  void OnNavigationCommitted(tabs::TabHandle tab_handle,
                             const std::optional<base::Uuid>& window_id,
                             content::NavigationHandle* navigation);

  // Adds the ids every tab payload carries. `contents` overrides the tab's own
  // WebContents, which is already gone for a closing tab.
  void AddTabIdentity(base::DictValue& payload,
                      const tabs::TabInterface* tab,
                      content::WebContents* contents) const;
  void AddWindowId(base::DictValue& payload,
                   const WindowState& state) const;

  // Sends one notification to every current subscriber of `event`. The
  // subscriber list is snapshotted, so a callback may subscribe or unsubscribe
  // during delivery.
  // `is_private` marks an event of an off-the-record window; it reaches only
  // subscribers with `include_private`.
  void Emit(std::string_view event,
            base::DictValue payload,
            bool is_private = false);

  void EmitTabCreated(const WindowState& state,
                      tabs::TabInterface* tab,
                      int index);
  void EmitTabClosed(const WindowState& state,
                     const TabStripModelChange::RemovedTab& removed);

  const RevisionSource revision_source_;

  // Profile-scoped observers, attached on the first Start().
  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<SessionBridge> session_bridge_ = nullptr;
  raw_ptr<WorkspaceService> workspace_service_ = nullptr;
  raw_ptr<extensions::ExtensionRegistry> extension_registry_ = nullptr;
  raw_ptr<content::DownloadManager> download_manager_ = nullptr;
  base::ScopedObservation<WorkspaceService, WorkspaceServiceObserver>
      workspace_observation_{this};
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      extension_observation_{this};

  std::map<raw_ptr<TabStripModel>, WindowState> windows_;

  base::ScopedObservation<BrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};
  bool power_observed_ = false;

  // Notification-only bookkeeping for downloads: a download reports many
  // updates, so the last "done" state per live item is kept to emit exactly
  // one download.finished per download. It is not browser state and is dropped
  // with the item or with Stop().
  std::map<raw_ptr<download::DownloadItem>, bool> download_done_;

  std::vector<Subscription> subscriptions_;
  SubscriptionId next_subscription_id_ = kNoSubscription;

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_EVENT_BRIDGE_H_
