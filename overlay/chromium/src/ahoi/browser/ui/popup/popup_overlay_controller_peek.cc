// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Link-Peek entry points of PopupOverlayController: previews of a link in a
// new WebContents and automatic Peek of a saved page's target=_blank click.

#include "ahoi/browser/ui/popup/popup_overlay_controller.h"

#include <memory>
#include <optional>

#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/popup/popup_types.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "base/auto_reset.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "third_party/blink/public/mojom/window_features/window_features.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace ahoi::popup_ui {

namespace {

std::optional<base::Uuid> OpenerWorkspace(BrowserWindowInterface* browser,
                                          content::WebContents* opener) {
  SessionBridge* const bridge =
      browser ? SessionBridgeFactory::GetForProfile(browser->GetProfile())
              : nullptr;
  tabs::TabInterface* const tab =
      opener ? tabs::TabInterface::MaybeGetFromContents(opener) : nullptr;
  return bridge && tab ? bridge->GetWorkspaceForTab(tab) : std::nullopt;
}

// A new WebContents for `url` in the opener's website session (ADR 0011), so
// it sees the same logins and never another Workspace's cookies.
std::unique_ptr<content::WebContents> CreateContentsInOpenerSession(
    content::WebContents* opener,
    const GURL& url) {
  content::BrowserContext* context = opener->GetBrowserContext();
  content::StoragePartition* partition = context->GetStoragePartition(
      opener->GetPrimaryMainFrame()->GetSiteInstance());
  if (!partition) {
    return nullptr;
  }
  const content::StoragePartitionConfig& config = partition->GetConfig();
  content::WebContents::CreateParams params(
      context, config.is_default()
                   ? content::SiteInstance::CreateForURL(context, url)
                   : content::SiteInstance::CreateForFixedStoragePartition(
                         context, url, config));
  return content::WebContents::Create(params);
}

// The intercepted request as the page sent it; the opener's own URL and
// origin are never substituted. Sanitizing again under the request's own
// policy keeps rel=noreferrer and Referrer-Policy: no-referrer silent.
void LoadRequest(content::WebContents* contents,
                 const popup::PeekRequest& request) {
  content::NavigationController::LoadURLParams load(request.url);
  load.transition_type = request.transition;
  load.initiator_origin = request.initiator_origin;
  load.referrer =
      content::Referrer::SanitizeForRequest(request.url, request.referrer);
  load.started_from_context_menu = request.started_from_context_menu;
  contents->GetController().LoadURLWithParams(load);
}

}  // namespace

bool PopupOverlayController::CanPeek(content::WebContents* opener,
                                     const GURL& url) {
  return popup::IsPeekableUrl(url) && CanHostFor(opener);
}

bool PopupOverlayController::ShowPeek(content::WebContents* opener,
                                      const popup::PeekRequest& request) {
  const GURL& url = request.url;
  if (!CanPeek(opener, url) || !opener->GetPrimaryMainFrame()) {
    return false;
  }
  std::unique_ptr<content::WebContents> contents =
      CreateContentsInOpenerSession(opener, url);
  if (!contents) {
    return false;
  }
  content::WebContents* peek = contents.get();
  if (!AdoptAndShow(opener, &contents, blink::mojom::WindowFeatures(),
                    /*user_gesture=*/true)) {
    return false;
  }
  // Like automatic Peek, a previewed link falls back to the tab it would have
  // opened (PEEK-4), never to a feature-less popup window.
  fallback_disposition_ = WindowOpenDisposition::kNewForegroundTab;
  peek_workspace_ = OpenerWorkspace(browser_, opener);
  LoadRequest(peek, request);
  return true;
}

bool PopupOverlayController::CanOpenInSplit(content::WebContents* opener,
                                            const GURL& url) {
  // An open overlay or a Peek waiting for its tab keeps the window's one
  // pending insertion; a link inside a preview is no tab and has no split.
  if (!browser_ || browser_->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !opener || !popup::IsPeekableUrl(url) || IsShowing() || pending_peek_ ||
      opener->GetBrowserContext() != browser_->GetProfile()) {
    return false;
  }
  return SplitAvailabilityFor(opener) ==
         popup::PopupSplitAvailability::kAvailable;
}

bool PopupOverlayController::OpenInSplit(content::WebContents* opener,
                                         const popup::PeekRequest& request) {
  if (!CanOpenInSplit(opener, request.url) || !opener->GetPrimaryMainFrame()) {
    return false;
  }
  std::unique_ptr<content::WebContents> contents =
      CreateContentsInOpenerSession(opener, request.url);
  // The new tab binds to the Workspace the window shows when it is inserted;
  // that has to be the opener's (Crest 142 R5).
  base::WeakPtr<content::WebContents> weak_opener = opener->GetWeakPtr();
  if (!contents || !SelectPeekWorkspace(OpenerWorkspace(browser_, opener)) ||
      !weak_opener) {
    return false;
  }
  TabStripModel* const model = browser_->GetTabStripModel();
  content::WebContents* const pane = contents.get();
  model->AddWebContents(std::move(contents), TabStripModel::kNoTab,
                        ui::PAGE_TRANSITION_LINK,
                        AddTabTypes::ADD_INHERIT_OPENER);
  const int pane_index = model->GetIndexOfWebContents(pane);
  const int opener_index = weak_opener
                               ? model->GetIndexOfWebContents(weak_opener.get())
                               : TabStripModel::kNoTab;
  if (pane_index == TabStripModel::kNoTab ||
      opener_index == TabStripModel::kNoTab ||
      !model
           ->CreateOrAddToSplitFromDrop(
               pane_index, opener_index,
               split_tabs::SplitTabArrangement::kLinear)
           .has_value()) {
    // Nothing was requested yet. The empty tab goes away again and the
    // caller keeps its own path (a preview or a new tab).
    const int inserted_index = model->GetIndexOfWebContents(pane);
    if (inserted_index != TabStripModel::kNoTab) {
      std::unique_ptr<content::WebContents> unused =
          model->DetachWebContentsAtForInsertion(inserted_index);
    }
    return false;
  }
  const int focused_index = model->GetIndexOfWebContents(pane);
  if (focused_index != TabStripModel::kNoTab) {
    model->ActivateTabAt(focused_index);
  }
  LoadRequest(pane, request);
  return true;
}

bool PopupOverlayController::TryAutoPeekNewWindow(
    content::WebContents* source,
    std::unique_ptr<content::WebContents>* new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture) {
  if (!new_contents || !*new_contents || !browser_ ||
      !browser_->GetProfile()->GetPrefs()->GetBoolean(
          popup::kAutoPeekFromSavedPagesPref) ||
      !CanPeek(source, target_url) ||
      !popup::ShouldAutoPeekNewWindow(source, new_contents->get(), target_url,
                                      disposition, window_features,
                                      user_gesture)) {
    return false;
  }
  // Sign-in, payment and passkey pages would leave the overlay again right
  // after their commit; they keep Chromium's tab from the start.
  if (!popup::IsOverlayEligible(popup::ClassifyPopupForOverlay(
          target_url, WindowOpenDisposition::kNewPopup,
          blink::mojom::WindowFeatures()))) {
    return false;
  }
  // Content has not started loading `new_contents` yet; it loads the link,
  // with its referrer and initiator, into the adopted WebContents once this
  // returns, so the page is requested exactly once and keeps its noopener
  // browsing context. A later fallback returns it to the tab Chromium would
  // have opened, not to a popup window.
  if (!AdoptAndShow(source, new_contents, blink::mojom::WindowFeatures(),
                    user_gesture)) {
    return false;
  }
  fallback_disposition_ = WindowOpenDisposition::kNewForegroundTab;
  peek_workspace_ = OpenerWorkspace(browser_, source);
  return true;
}

void PopupOverlayController::OpenAfterOpenerLeft() {
  if (fallback_disposition_ == WindowOpenDisposition::kNewPopup) {
    OpenPopupInSeparateWindow(popup::PopupFallbackReason::kOpenerClosed);
    return;
  }
  // The opener may be leaving the TabStripModel inside a guarded detach
  // (dragged or moved to another window), where a synchronous insertion would
  // re-enter the model. Release now so the overlay never outlives its pane,
  // and insert the same WebContents on the next task. That task is queued
  // before any input that could adopt and release another Peek.
  DCHECK(!pending_peek_);
  const WindowOpenDisposition disposition = fallback_disposition_;
  const bool user_gesture = original_user_gesture_;
  std::optional<base::Uuid> workspace = PeekWorkspace();
  pending_peek_ = service_.ReleaseForTransfer();
  if (!pending_peek_) {
    return;
  }
  DismissOverlayView(/*animate=*/true, /*restore_focus=*/false);
  ClearFocusReturnTarget();
  ClearRequestMetadata();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&PopupOverlayController::InsertPendingPeek,
                                weak_ptr_factory_.GetWeakPtr(), disposition,
                                user_gesture, std::move(workspace)));
}

void PopupOverlayController::InsertPendingPeek(
    WindowOpenDisposition disposition,
    bool user_gesture,
    std::optional<base::Uuid> workspace) {
  std::unique_ptr<content::WebContents> peek = std::move(pending_peek_);
  if (!peek || !browser_) {
    return;
  }
  // A window that started closing meanwhile, or a Workspace that cannot be
  // shown, never takes the tab; the preview stays reachable in its own window.
  if (browser_->capabilities()->IsAttemptingToCloseBrowser() ||
      browser_->IsDeleteScheduled() || !SelectPeekWorkspace(workspace)) {
    disposition = WindowOpenDisposition::kNewPopup;
  }
  const GURL target_url = peek->GetVisibleURL();
  chrome::AddWebContents(browser_, nullptr, std::move(peek), target_url,
                         disposition, blink::mojom::WindowFeatures(),
                         NavigateParams::WindowAction::kShowWindow,
                         user_gesture);
}

std::optional<base::Uuid> PopupOverlayController::PeekWorkspace() const {
  // The opener's tab binding is already gone once its close is reported.
  std::optional<base::Uuid> workspace =
      OpenerWorkspace(browser_, service_.opener());
  return workspace ? workspace : peek_workspace_;
}

bool PopupOverlayController::IsPeekWorkspaceShown(
    const std::optional<base::Uuid>& workspace) const {
  SessionBridge* const bridge =
      browser_ ? SessionBridgeFactory::GetForProfile(browser_->GetProfile())
               : nullptr;
  return !workspace || !bridge ||
         workspace == bridge->GetActiveWorkspaceForWindow(browser_);
}

bool PopupOverlayController::SelectPeekWorkspace(
    const std::optional<base::Uuid>& workspace) {
  if (IsPeekWorkspaceShown(workspace)) {
    return true;
  }
  // The switch synchronously activates that Workspace's last tab. The caller
  // moves this preview itself; OnActiveTabChanged must not request a close
  // that would later reach the inserted tab.
  base::AutoReset<bool> selecting(&selecting_peek_workspace_, true);
  return SessionBridgeFactory::GetForProfile(browser_->GetProfile())
      ->SetActiveWorkspaceForWindow(
          browser_, *workspace, WorkspaceActivationSource::kDataReconciliation);
}

bool PopupOverlayController::IsSavedPage(content::WebContents* contents) {
  tabs::TabInterface* const tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  SessionBridge* const bridge =
      browser_ ? SessionBridgeFactory::GetForProfile(browser_->GetProfile())
               : nullptr;
  if (!tab || !bridge || !bridge->tab_tree_store()) {
    return false;
  }
  const std::optional<session::TabSessionMetadata> metadata =
      bridge->GetTabSessionMetadata(tab);
  // A temporary tab is bound to a temporary tree row too; only a page the
  // user saved counts.
  tab_tree::TreeNode node;
  return metadata && metadata->tree_node_id.has_value() &&
         bridge->tab_tree_store()->GetNode(*metadata->tree_node_id, &node) ==
             tab_tree::TabTreeStore::Result::kOk &&
         !node.is_temporary;
}

}  // namespace ahoi::popup_ui
