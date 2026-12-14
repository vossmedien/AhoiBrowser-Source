// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/popup/popup_overlay_controller.h"

#include <memory>
#include <utility>

#include "ahoi/browser/popup/popup_types.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/appearance/appearance_runtime_signals.h"
#include "ahoi/browser/ui/popup/popup_overlay_controller_notice.h"
#include "ahoi/browser/ui/popup/popup_overlay_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "components/tabs/public/split_tab_collection.h"
#include "components/tabs/public/split_tab_data.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/window_features/window_features.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"

namespace ahoi::popup_ui {

namespace {

std::u16string FallbackNotice(popup::PopupFallbackReason reason,
                              WindowOpenDisposition disposition) {
  return l10n_util::GetStringUTF16(
      FallbackNoticeMessageId(reason, disposition));
}

// Handoff 011 S7: a promoted popup keeps the opener's website session, so it
// must join the opener's Workspace. Selecting that Workspace before the
// insertion lets SessionBridge bind the new tab to it, instead of to whichever
// Workspace the window shows by then. False only when a needed switch failed;
// the caller then keeps the popup rather than landing it in the wrong
// Workspace (Crest 142 R5).
[[nodiscard]] bool SelectOpenerWorkspace(BrowserWindowInterface* browser,
                                         content::WebContents* opener) {
  SessionBridge* const bridge =
      browser ? SessionBridgeFactory::GetForProfile(browser->GetProfile())
              : nullptr;
  tabs::TabInterface* const opener_tab =
      opener ? tabs::TabInterface::MaybeGetFromContents(opener) : nullptr;
  if (!bridge || !opener_tab) {
    return true;
  }
  const std::optional<base::Uuid> workspace =
      bridge->GetWorkspaceForTab(opener_tab);
  if (!workspace.has_value() ||
      workspace == bridge->GetActiveWorkspaceForWindow(browser)) {
    return true;
  }
  return bridge->SetActiveWorkspaceForWindow(
      browser, *workspace, WorkspaceActivationSource::kDataReconciliation);
}

}  // namespace

PopupOverlayController::PopupOverlayController(BrowserWindowInterface* browser,
                                               views::View* contents_host,
                                               OpenerPaneProvider provider)
    : browser_(browser),
      contents_host_(contents_host),
      opener_pane_provider_(std::move(provider)) {
  CHECK(browser_);
  CHECK(contents_host_);
  contents_host_observation_.Observe(contents_host_);
  active_tab_subscription_ = browser_->RegisterActiveTabDidChange(
      base::BindRepeating(&PopupOverlayController::OnActiveTabChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  popup::AddLinkPeekHost(this);
}

PopupOverlayController::~PopupOverlayController() {
  active_tab_subscription_ = {};
  popup::RemoveLinkPeekHost(this);
  weak_ptr_factory_.InvalidateWeakPtrs();
  opener_pane_observation_.Reset();
  contents_host_observation_.Reset();
  RemoveOverlayViewImmediately();
  if (browser_ && service_.popup_contents()) {
    browser_->SetAsDelegateForAhoiPopupOverlay(service_.popup_contents(),
                                               /*set_delegate=*/false);
  }
  service_.ResetForShutdown();
  pending_peek_.reset();
  ClearFocusReturnTarget();
  browser_ = nullptr;
  contents_host_ = nullptr;
}

bool PopupOverlayController::CanHostFor(content::WebContents* opener) const {
  if (!browser_ || browser_->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !opener || IsShowing() || popup_view_ || pending_peek_ ||
      !contents_host_ || !contents_host_->GetWidget() ||
      opener->GetBrowserContext() != browser_->GetProfile()) {
    return false;
  }
  // A background or detached opener has no pane to cover without creating a
  // misleading window-wide overlay. Keep it on Chromium's native path.
  return opener_pane_provider_ && opener_pane_provider_.Run(opener);
}

bool PopupOverlayController::TryShow(
    content::WebContents* opener,
    std::unique_ptr<content::WebContents>* popup_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture) {
  if (!popup_contents || !*popup_contents || !user_gesture ||
      !CanHostFor(opener) ||
      opener->GetBrowserContext() != (*popup_contents)->GetBrowserContext()) {
    return false;
  }
  if (!popup::IsOverlayEligible(popup::ClassifyPopupForOverlay(
          target_url, disposition, window_features))) {
    return false;
  }
  return AdoptAndShow(opener, popup_contents, window_features, user_gesture);
}

bool PopupOverlayController::AdoptAndShow(
    content::WebContents* opener,
    std::unique_ptr<content::WebContents>* popup_contents,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture) {
  // A detached popup has no TabModel yet. Browser attaches Chromium's
  // idempotent tab helpers and all delegate-side observers explicitly; the
  // matching teardown happens synchronously before every ownership transfer.
  browser_->SetAsDelegateForAhoiPopupOverlay(popup_contents->get(),
                                             /*set_delegate=*/true);
  appearance_signal_source_ =
      std::make_unique<appearance::AppearanceRuntimeSignalSource>(
          browser_->GetProfile()->GetPrefs(),
          base::BindRepeating(&PopupOverlayController::OnAppearanceChanged,
                              weak_ptr_factory_.GetWeakPtr()));
  initial_window_features_ = window_features.Clone();
  original_user_gesture_ = user_gesture;
  fallback_disposition_ = WindowOpenDisposition::kNewPopup;
  CaptureFocusReturnTarget(opener);
  if (!service_.Adopt(opener, popup_contents)) {
    browser_->SetAsDelegateForAhoiPopupOverlay(popup_contents->get(),
                                               /*set_delegate=*/false);
    ClearFocusReturnTarget();
    ClearRequestMetadata();
    appearance_signal_source_.reset();
    return false;
  }
  ObserveOpenerPane();
  CreateOverlayView();
  if (popup_view_) {
    return true;
  }

  // View creation is expected to be infallible after the preflight above, but
  // never consume a WebContents if its browser-owned host disappeared during
  // setup. ReleaseForTransfer() performs the symmetric delegate teardown.
  *popup_contents = service_.ReleaseForTransfer();
  ClearFocusReturnTarget();
  ClearRequestMetadata();
  appearance_signal_source_.reset();
  return false;
}

bool PopupOverlayController::OwnsContents(
    const content::WebContents* contents) const {
  return service_.OwnsContents(contents);
}

bool PopupOverlayController::ActivateOwnedContents(
    content::WebContents* contents) {
  if (!OwnsContents(contents) || !popup_view_) {
    return false;
  }
  if (browser_ && browser_->GetWindow()) {
    browser_->GetWindow()->Activate();
  }
  popup_view_->FocusWebContents();
  return true;
}

bool PopupOverlayController::CloseOwnedContents(
    content::WebContents* contents) {
  if (!service_.CloseOwnedContents(contents)) {
    return false;
  }
  DismissOverlayView(/*animate=*/true, /*restore_focus=*/true);
  ClearRequestMetadata();
  return true;
}

bool PopupOverlayController::HandleBeforeUnloadFired(
    content::WebContents* contents,
    bool proceed,
    bool* proceed_to_fire_unload) {
  if (!service_.HandleBeforeUnloadFired(contents, proceed,
                                       proceed_to_fire_unload)) {
    return false;
  }
  if (!proceed && popup_view_ && !popup_view_->GetVisible()) {
    // Cancel leaving the preview returns to its source, not an invisible
    // modal over the newly selected tab. Recheck identity after the ACK unwinds.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&PopupOverlayController::RestoreOpenerAfterCancelledClose,
                       weak_ptr_factory_.GetWeakPtr(), contents->GetWeakPtr()));
  }
  return true;
}

bool PopupOverlayController::OpenOwnedContentsInSeparateWindow(
    content::WebContents* contents,
    popup::PopupFallbackReason reason) {
  return OwnsContents(contents) && OpenPopupInSeparateWindow(reason);
}

void PopupOverlayController::OnContentsWillClose(
    content::WebContents* contents) {
  if (contents && contents == service_.opener()) {
    OpenAfterOpenerLeft();
  }
}

views::View* PopupOverlayController::overlay_view_for_testing() const {
  return popup_view_;
}

void PopupOverlayController::CreateOverlayView() {
  if (popup_view_ || !service_.popup_contents() || !contents_host_ ||
      !appearance_signal_source_) {
    return;
  }
  auto popup_view = std::make_unique<PopupOverlayView>(
      service_.popup_contents()->GetBrowserContext(),
      base::BindRepeating(&PopupOverlayController::RequestClosePopup,
                          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(&PopupOverlayController::PromotePopupToTab,
                          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(&PopupOverlayController::SplitPopupWithOpener,
                          weak_ptr_factory_.GetWeakPtr()),
      appearance_signal_source_->policy());
  popup_view_ = contents_host_->AddChildView(std::move(popup_view));
  popup_view_->SetWebContents(service_.popup_contents());
  popup_view_->SetDisplayedOrigin(service_.displayed_origin());
  popup_view_->SetSplitAvailability(GetSplitAvailability());
  if (initial_window_features_) {
    popup_view_->SetPreferredCardSize(
        gfx::Size(initial_window_features_->has_width
                      ? initial_window_features_->bounds.width()
                      : 0,
                  initial_window_features_->has_height
                      ? initial_window_features_->bounds.height()
                      : 0));
  }
  popup_view_->SetVisible(true);
  UpdateOverlayBounds();
  contents_host_->ReorderChildView(popup_view_,
                                   contents_host_->children().size() - 1);
  popup_view_->AnimateIn();
  popup_view_->FocusWebContents();
}

void PopupOverlayController::RequestClosePopup() {
  service_.RequestClose();
}

void PopupOverlayController::OnActiveTabChanged(BrowserWindowInterface*) {
  if (!popup_view_ || !service_.popup_contents() || selecting_peek_workspace_) {
    return;
  }
  tabs::TabInterface* const active = browser_->GetActiveTabInterface();
  if (active && active->GetContents() == service_.opener()) {
    ObserveOpenerPane();
    popup_view_->SetVisible(true);
    return;
  }
  // Hide synchronously before the new tab is painted. Closing still goes
  // through native BeforeUnload, so a dirty preview is never discarded here.
  popup_view_->SetVisible(false);
  ClearFocusReturnTarget();
  service_.RequestClose();
}

void PopupOverlayController::RestoreOpenerAfterCancelledClose(
    base::WeakPtr<content::WebContents> popup) {
  if (!service_.OwnsContents(popup.get()) || !popup_view_) {
    return;
  }
  const bool workspace_ready =
      service_.opener() && SelectOpenerWorkspace(browser_, service_.opener());
  // Workspace activation can synchronously detach the opener and transfer
  // this preview. Never apply its delayed close acknowledgement to a new one.
  if (!service_.OwnsContents(popup.get()) || !popup_view_) {
    return;
  }
  const int index = workspace_ready
                        ? browser_->GetTabStripModel()->GetIndexOfWebContents(
                              service_.opener())
                        : TabStripModel::kNoTab;
  if (index == TabStripModel::kNoTab) {
    // The draft survived Cancel but its source is gone or cannot be shown.
    // Reuse the native opener-close transfer rather than leave it hidden.
    OpenAfterOpenerLeft();
    return;
  }
  browser_->GetTabStripModel()->ActivateTabAt(index);
  ObserveOpenerPane();
  popup_view_->SetVisible(true);
  CaptureFocusReturnTarget(service_.opener());
  popup_view_->FocusWebContents();
}

void PopupOverlayController::PromotePopupToTab() {
  if (!browser_ || !service_.popup_contents()) {
    return;
  }
  content::WebContents* const popup = service_.popup_contents();
  if (!SelectOpenerWorkspace(browser_, service_.opener())) {
    return;
  }
  std::unique_ptr<content::WebContents> contents =
      service_.ReleaseForTransfer();
  if (!contents) {
    return;
  }
  DismissOverlayView(/*animate=*/true, /*restore_focus=*/false);
  ClearFocusReturnTarget();
  ClearRequestMetadata();
  browser_->GetTabStripModel()->AddWebContents(
      std::move(contents), TabStripModel::kNoTab, ui::PAGE_TRANSITION_LINK,
      AddTabTypes::ADD_ACTIVE | AddTabTypes::ADD_INHERIT_OPENER);
  DCHECK_NE(browser_->GetTabStripModel()->GetIndexOfWebContents(popup),
            TabStripModel::kNoTab);
}

void PopupOverlayController::SplitPopupWithOpener() {
  if (!browser_ || !service_.popup_contents()) {
    return;
  }
  const popup::PopupSplitAvailability availability = GetSplitAvailability();
  if (availability != popup::PopupSplitAvailability::kAvailable) {
    ShowSplitRejection(availability);
    return;
  }

  TabStripModel* const model = browser_->GetTabStripModel();
  if (!SelectOpenerWorkspace(browser_, service_.opener())) {
    return;
  }
  base::WeakPtr<content::WebContents> opener = service_.opener()->GetWeakPtr();
  content::WebContents* const popup = service_.popup_contents();
  std::unique_ptr<content::WebContents> contents =
      service_.ReleaseForTransfer();
  if (!contents) {
    return;
  }

  // Full groups were rejected before ownership changed. The unexpected-failure
  // rollback below still restores the same WebContents, form state and history
  // instead of silently promoting it to a standalone tab.
  model->AddWebContents(std::move(contents), TabStripModel::kNoTab,
                        ui::PAGE_TRANSITION_LINK,
                        AddTabTypes::ADD_INHERIT_OPENER);
  const int popup_index = model->GetIndexOfWebContents(popup);
  const int opener_index = model->GetIndexOfWebContents(opener.get());
  const bool did_split =
      popup_index != TabStripModel::kNoTab &&
      opener_index != TabStripModel::kNoTab &&
      model
          ->CreateOrAddToSplitFromDrop(popup_index, opener_index,
                                       split_tabs::SplitTabArrangement::kLinear)
          .has_value();
  if (did_split) {
    const int focused_popup_index = model->GetIndexOfWebContents(popup);
    if (focused_popup_index != TabStripModel::kNoTab) {
      model->ActivateTabAt(focused_popup_index);
    }
    DismissOverlayView(/*animate=*/true, /*restore_focus=*/false);
    ClearFocusReturnTarget();
    ClearRequestMetadata();
    return;
  }

  std::unique_ptr<content::WebContents> rejected_contents;
  const int inserted_index = model->GetIndexOfWebContents(popup);
  if (inserted_index != TabStripModel::kNoTab) {
    rejected_contents = model->DetachWebContentsAtForInsertion(inserted_index);
  }
  if (rejected_contents &&
      service_.RestoreAfterRejectedTransfer(opener.get(), &rejected_contents)) {
    browser_->SetAsDelegateForAhoiPopupOverlay(service_.popup_contents(),
                                               /*set_delegate=*/true);
    ObserveOpenerPane();
    const int restored_opener_index =
        opener ? model->GetIndexOfWebContents(opener.get())
               : TabStripModel::kNoTab;
    if (restored_opener_index != TabStripModel::kNoTab) {
      model->ActivateTabAt(restored_opener_index);
    }
    ShowSplitRejection(opener
                           ? popup::PopupSplitAvailability::kOpenerNotInWindow
                           : popup::PopupSplitAvailability::kOpenerMissing);
    return;
  }

  // The service was empty immediately before insertion, so a detached popup
  // must always be restorable. Reaching this means Chromium destroyed the
  // inserted WebContents itself; there is no standalone-tab fallback.
  DCHECK(!rejected_contents);
  DismissOverlayView(/*animate=*/true, /*restore_focus=*/false);
  ClearFocusReturnTarget();
  ClearRequestMetadata();
}

bool PopupOverlayController::OpenPopupInSeparateWindow(
    popup::PopupFallbackReason reason) {
  if (!browser_ || !service_.popup_contents()) {
    return false;
  }
  content::WebContents* const popup = service_.popup_contents();
  WindowOpenDisposition disposition = fallback_disposition_;
  if (disposition != WindowOpenDisposition::kNewPopup &&
      !SelectPeekWorkspace(PeekWorkspace())) {
    disposition = WindowOpenDisposition::kNewPopup;
  }
  // Workspace activation can detach the opener and transfer this preview.
  if (!service_.OwnsContents(popup)) {
    return false;
  }
  content::WebContents* const opener = service_.opener();
  const GURL target_url = popup->GetVisibleURL();
  if (popup_view_) {
    popup_view_->ShowStatus(FallbackNotice(reason, disposition),
                            /*is_error=*/false);
  }
  std::unique_ptr<content::WebContents> contents =
      service_.ReleaseForTransfer();
  if (!contents) {
    return false;
  }
  DismissOverlayView(/*animate=*/true, /*restore_focus=*/false);
  ClearFocusReturnTarget();

  blink::mojom::WindowFeatures default_features;
  const blink::mojom::WindowFeatures& window_features =
      initial_window_features_ ? *initial_window_features_ : default_features;
  content::WebContents* const inserted = chrome::AddWebContents(
      browser_, opener, std::move(contents), target_url, disposition,
      window_features, NavigateParams::WindowAction::kShowWindow,
      original_user_gesture_);
  ClearRequestMetadata();
  return inserted == popup;
}

popup::PopupSplitAvailability PopupOverlayController::GetSplitAvailability()
    const {
  return SplitAvailabilityFor(service_.opener());
}

popup::PopupSplitAvailability PopupOverlayController::SplitAvailabilityFor(
    content::WebContents* opener) const {
  if (!browser_ || !opener) {
    return popup::ClassifySplitAvailability(opener != nullptr, false, 0u,
                                            tabs::SplitTabCollection::kMaxTabs);
  }
  TabStripModel* const model = browser_->GetTabStripModel();
  const int opener_index = model->GetIndexOfWebContents(opener);
  size_t pane_count = 1u;
  if (opener_index != TabStripModel::kNoTab) {
    tabs::TabInterface* const opener_tab = model->GetTabAtIndex(opener_index);
    if (opener_tab && opener_tab->IsSplit()) {
      split_tabs::SplitTabData* const split_data =
          model->GetSplitData(opener_tab->GetSplit().value());
      pane_count = split_data ? split_data->ListTabs().size()
                              : tabs::SplitTabCollection::kMaxTabs;
    }
  }
  return popup::ClassifySplitAvailability(
      true, opener_index != TabStripModel::kNoTab, pane_count,
      tabs::SplitTabCollection::kMaxTabs);
}

void PopupOverlayController::ShowSplitRejection(
    popup::PopupSplitAvailability availability) {
  if (!popup_view_) {
    return;
  }
  popup_view_->SetSplitAvailability(availability);
  popup_view_->ShowStatus(
      l10n_util::GetStringUTF16(
          availability == popup::PopupSplitAvailability::kSplitFull
              ? IDS_AHOI_POPUP_SPLIT_FULL
              : IDS_AHOI_POPUP_SPLIT_UNAVAILABLE),
      /*is_error=*/true);
}

void PopupOverlayController::ObserveOpenerPane() {
  opener_pane_observation_.Reset();
  opener_pane_ = nullptr;
  if (!opener_pane_provider_ || !service_.opener()) {
    return;
  }
  opener_pane_ = opener_pane_provider_.Run(service_.opener());
  if (opener_pane_ && opener_pane_ != contents_host_) {
    opener_pane_observation_.Observe(opener_pane_);
  }
  UpdateOverlayBounds();
}

void PopupOverlayController::DismissOverlayView(bool animate,
                                                bool restore_focus) {
  if (!popup_view_) {
    if (restore_focus) {
      ScheduleFocusRestore();
    } else {
      ClearFocusReturnTarget();
    }
    return;
  }
  popup_view_->SetWebContents(nullptr);
  if (!animate) {
    RemoveOverlayViewImmediately();
    if (restore_focus) {
      ScheduleFocusRestore();
    } else {
      ClearFocusReturnTarget();
    }
    return;
  }
  if (dismissal_pending_) {
    dismissal_restore_focus_ |= restore_focus;
    return;
  }
  dismissal_pending_ = true;
  dismissal_restore_focus_ = restore_focus;
  const uint64_t generation = ++dismissal_generation_;
  popup_view_->AnimateOut(
      base::BindOnce(&PopupOverlayController::FinishOverlayDismissal,
                     weak_ptr_factory_.GetWeakPtr(), generation));
}

void PopupOverlayController::FinishOverlayDismissal(uint64_t generation) {
  if (!dismissal_pending_ || generation != dismissal_generation_) {
    return;
  }
  const bool restore_focus = dismissal_restore_focus_;
  RemoveOverlayViewImmediately();
  if (restore_focus) {
    ScheduleFocusRestore();
  } else {
    ClearFocusReturnTarget();
  }
}

void PopupOverlayController::RemoveOverlayViewImmediately() {
  ++dismissal_generation_;
  dismissal_pending_ = false;
  dismissal_restore_focus_ = false;
  appearance_signal_source_.reset();
  if (!popup_view_) {
    return;
  }
  PopupOverlayView* const popup_view = popup_view_;
  popup_view_ = nullptr;
  popup_view->SetWebContents(nullptr);
  if (contents_host_ && popup_view->parent() == contents_host_) {
    contents_host_->RemoveChildViewT(popup_view);
  }
}

void PopupOverlayController::CaptureFocusReturnTarget(
    content::WebContents* opener) {
  ClearFocusReturnTarget();
  if (opener) {
    focus_return_contents_ = opener->GetWeakPtr();
  }
  if (!contents_host_) {
    return;
  }
  if (views::FocusManager* const focus_manager =
          contents_host_->GetFocusManager()) {
    focus_return_view_tracker_.SetView(focus_manager->GetFocusedView());
  }
}

void PopupOverlayController::ClearFocusReturnTarget() {
  focus_return_view_tracker_.SetView(nullptr);
  focus_return_contents_.reset();
}

void PopupOverlayController::ScheduleFocusRestore() {
  if (!focus_return_view_tracker_.view() && !focus_return_contents_) {
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&PopupOverlayController::RestoreFocus,
                                weak_ptr_factory_.GetWeakPtr()));
}

void PopupOverlayController::RestoreFocus() {
  views::View* const view = focus_return_view_tracker_.view();
  base::WeakPtr<content::WebContents> contents = focus_return_contents_;
  ClearFocusReturnTarget();
  if (popup_view_) {
    return;
  }
  if (view && view->GetVisible() && view->GetWidget()) {
    view->RequestFocus();
    return;
  }
  if (!contents || !browser_ ||
      browser_->capabilities()->IsAttemptingToCloseBrowser() ||
      browser_->IsDeleteScheduled()) {
    return;
  }
  const int opener_index =
      browser_->GetTabStripModel()->GetIndexOfWebContents(contents.get());
  if (opener_index == TabStripModel::kNoTab || !opener_pane_provider_ ||
      !opener_pane_provider_.Run(contents.get())) {
    return;
  }
  browser_->GetTabStripModel()->ActivateTabAt(opener_index);
  if (browser_->GetWindow()) {
    browser_->GetWindow()->Activate();
  }
  contents->Focus();
}

void PopupOverlayController::UpdateOverlayBounds() {
  if (popup_view_ && contents_host_) {
    gfx::Rect bounds = contents_host_->GetLocalBounds();
    if (opener_pane_ && opener_pane_->GetVisible() &&
        opener_pane_->GetWidget() == contents_host_->GetWidget()) {
      bounds = opener_pane_->GetLocalBounds();
      bounds = views::View::ConvertRectToTarget(opener_pane_, contents_host_,
                                                bounds);
    }
    popup_view_->SetBoundsRect(bounds);
    popup_view_->InvalidateLayout();
  }
}

void PopupOverlayController::OnAppearanceChanged(
    const appearance::GlassPolicy& policy) {
  if (!popup_view_) {
    return;
  }
  popup_view_->SetAppearance(policy);
  if (policy.reduced_motion && dismissal_pending_) {
    // Do not delete AppearanceRuntimeSignalSource from inside its own change
    // callback. Completing on the next UI task still makes reduced motion
    // effectively immediate and keeps the source lifetime non-reentrant.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&PopupOverlayController::FinishOverlayDismissal,
                       weak_ptr_factory_.GetWeakPtr(), dismissal_generation_));
  }
}

void PopupOverlayController::ClearRequestMetadata() {
  opener_pane_observation_.Reset();
  opener_pane_ = nullptr;
  initial_window_features_.reset();
  original_user_gesture_ = false;
  fallback_disposition_ = WindowOpenDisposition::kNewPopup;
  peek_workspace_.reset();
}

void PopupOverlayController::OnPopupServiceStateChanged() {
  if (!popup_view_ || !service_.popup_contents()) {
    return;
  }
  popup_view_->SetWebContents(service_.popup_contents());
  popup_view_->SetDisplayedOrigin(service_.displayed_origin());
  popup_view_->SetSplitAvailability(GetSplitAvailability());
}

void PopupOverlayController::OnPopupServiceWillDetach() {
  if (browser_ && service_.popup_contents()) {
    browser_->SetAsDelegateForAhoiPopupOverlay(service_.popup_contents(),
                                               /*set_delegate=*/false);
  }
  if (popup_view_) {
    popup_view_->SetWebContents(nullptr);
  }
}

void PopupOverlayController::OnPopupServiceFallbackRequested(
    popup::PopupFallbackReason reason) {
  // A committed-navigation observer must not reparent its WebContents while
  // Chromium is still unwinding that commit. Transfer on the next UI task.
  // A Peek whose Workspace must still be selected may end up in a window;
  // the transfer then shows the notice for the place actually used.
  if (popup_view_ &&
      (fallback_disposition_ == WindowOpenDisposition::kNewPopup ||
       IsPeekWorkspaceShown(PeekWorkspace()))) {
    popup_view_->ShowStatus(FallbackNotice(reason, fallback_disposition_),
                            /*is_error=*/false);
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<PopupOverlayController> controller,
             base::WeakPtr<content::WebContents> popup,
             popup::PopupFallbackReason reason) {
            if (controller && controller->service_.OwnsContents(popup.get())) {
              controller->OpenPopupInSeparateWindow(reason);
            }
          },
          weak_ptr_factory_.GetWeakPtr(),
          service_.popup_contents()->GetWeakPtr(), reason),
      visual_style::kPopupFallbackNoticeDuration);
}

void PopupOverlayController::OnViewBoundsChanged(views::View* observed_view) {
  if (observed_view == contents_host_ || observed_view == opener_pane_) {
    UpdateOverlayBounds();
  }
}

void PopupOverlayController::OnViewIsDeleting(views::View* observed_view) {
  if (observed_view == opener_pane_) {
    opener_pane_observation_.Reset();
    opener_pane_ = nullptr;
    UpdateOverlayBounds();
    // MultiContentsView may replace a pane host while preserving the opener
    // WebContents. Re-resolve after deletion instead of leaving the overlay
    // bound to the whole window for the remainder of its lifetime.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<PopupOverlayController> controller) {
                         if (controller && controller->service_.IsShowing()) {
                           controller->ObserveOpenerPane();
                         }
                       },
                       weak_ptr_factory_.GetWeakPtr()));
    return;
  }
  if (observed_view != contents_host_) {
    return;
  }
  contents_host_observation_.Reset();
  opener_pane_observation_.Reset();
  ++dismissal_generation_;
  dismissal_pending_ = false;
  dismissal_restore_focus_ = false;
  popup_view_ = nullptr;
  opener_pane_ = nullptr;
  contents_host_ = nullptr;
  if (browser_ && service_.popup_contents()) {
    browser_->SetAsDelegateForAhoiPopupOverlay(service_.popup_contents(),
                                               /*set_delegate=*/false);
  }
  service_.ResetForShutdown();
  appearance_signal_source_.reset();
  ClearFocusReturnTarget();
  ClearRequestMetadata();
}

}  // namespace ahoi::popup_ui
