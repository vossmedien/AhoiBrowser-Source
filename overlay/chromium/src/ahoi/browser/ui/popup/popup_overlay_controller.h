// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_H_
#define AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "ahoi/browser/popup/link_peek.h"
#include "ahoi/browser/popup/popup_overlay_service.h"
#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/uuid.h"
#include "third_party/blink/public/mojom/window_features/window_features.mojom-forward.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"

namespace content {
class WebContents;
}  // namespace content

namespace views {
class View;
}  // namespace views

class BrowserWindowInterface;
class GURL;

namespace ahoi::appearance {
class AppearanceRuntimeSignalSource;
struct GlassPolicy;
}  // namespace ahoi::appearance

namespace ahoi::popup_ui {

class PopupOverlayView;

// Window adapter for PopupOverlayService. Views, Browser, TabStripModel and
// native-window fallback are kept here so the service remains independently
// testable and owns exactly one WebContents lifecycle.
class PopupOverlayController final
    : public views::ViewObserver,
      public popup::PopupOverlayService::Observer,
      public popup::LinkPeekHost {
 public:
  using OpenerPaneProvider =
      base::RepeatingCallback<views::View*(content::WebContents*)>;

  PopupOverlayController(BrowserWindowInterface* browser,
                         views::View* contents_host,
                         OpenerPaneProvider opener_pane_provider);
  PopupOverlayController(const PopupOverlayController&) = delete;
  PopupOverlayController& operator=(const PopupOverlayController&) = delete;
  ~PopupOverlayController() override;

  // Takes ownership only for a conservative, user-initiated web popup in a
  // normal Ahoi browser window. False leaves Chromium's native popup path
  // completely intact and does not consume `*popup_contents`.
  bool TryShow(content::WebContents* opener,
               std::unique_ptr<content::WebContents>* popup_contents,
               const GURL& target_url,
               WindowOpenDisposition disposition,
               const blink::mojom::WindowFeatures& window_features,
               bool user_gesture);

  // Automatic Peek (opt-in) for a plain target=_blank click on a saved page
  // that leaves its site: adopts the new window Chromium was about to add as
  // a tab, before content loads it, instead of loading the link a second
  // time. Popups with features and sign-in, payment or passkey pages keep
  // the tab. False leaves `*new_contents` to Chromium's tab path.
  bool TryAutoPeekNewWindow(content::WebContents* source,
                            std::unique_ptr<content::WebContents>* new_contents,
                            const GURL& target_url,
                            WindowOpenDisposition disposition,
                            const blink::mojom::WindowFeatures& window_features,
                            bool user_gesture);

  // popup::LinkPeekHost: previews a link of `opener` in this overlay, in a
  // new WebContents of the opener's website session, with the request's own
  // referrer and initiator. Closing keeps the page below as it was;
  // promotion to a tab or split reuses the same WebContents.
  bool CanPeek(content::WebContents* opener, const GURL& url) override;
  bool ShowPeek(content::WebContents* opener,
                const popup::PeekRequest& request) override;
  bool IsSavedPage(content::WebContents* contents) override;
  // "Link im Split öffnen": a link of `opener` loads in a new tab of the
  // opener's website session that joins the opener as another pane. The
  // opener keeps its page; the new pane takes the focus.
  bool CanOpenInSplit(content::WebContents* opener, const GURL& url) override;
  bool OpenInSplit(content::WebContents* opener,
                   const popup::PeekRequest& request) override;

  bool IsShowing() const { return service_.IsShowing(); }
  bool OwnsContents(const content::WebContents* contents) const;
  bool ActivateOwnedContents(content::WebContents* contents);
  bool CloseOwnedContents(content::WebContents* contents);
  bool HandleBeforeUnloadFired(content::WebContents* contents,
                               bool proceed,
                               bool* proceed_to_fire_unload);

  // Returns true when an owned popup was moved onto Chromium's native window
  // path. Browser uses this before an unsupported content-fullscreen request.
  bool OpenOwnedContentsInSeparateWindow(content::WebContents* contents,
                                         popup::PopupFallbackReason reason);

  // Keeps child-window semantics when the overlay's anchor tab closes.
  void OnContentsWillClose(content::WebContents* contents);

  views::View* overlay_view_for_testing() const;
  PopupOverlayView* popup_view_for_testing() const { return popup_view_; }
  content::WebContents* popup_contents_for_testing() const {
    return service_.popup_contents();
  }

 private:
  // The shared preflight of popups and Peek: a normal window of the same
  // Profile whose visible pane shows `opener`, with no overlay open and no
  // released Peek waiting for its tab.
  bool CanHostFor(content::WebContents* opener) const;
  bool AdoptAndShow(content::WebContents* opener,
                    std::unique_ptr<content::WebContents>* contents,
                    const blink::mojom::WindowFeatures& window_features,
                    bool user_gesture);
  void CreateOverlayView();
  void RequestClosePopup();
  void OnActiveTabChanged(BrowserWindowInterface* browser);
  void RestoreOpenerAfterCancelledClose(
      base::WeakPtr<content::WebContents> popup);
  void PromotePopupToTab();
  void SplitPopupWithOpener();
  bool OpenPopupInSeparateWindow(popup::PopupFallbackReason reason);
  // Native opener-close fallback: a popup window, or for a Peek the tab its
  // link would have opened, in the opener's Workspace.
  void OpenAfterOpenerLeft();
  void InsertPendingPeek(WindowOpenDisposition disposition,
                         bool user_gesture,
                         std::optional<base::Uuid> workspace);
  // A Peek keeps its opener Workspace's website session (Crest 142 R5).
  std::optional<base::Uuid> PeekWorkspace() const;
  // True when no switch is needed to show `workspace` in this window.
  bool IsPeekWorkspaceShown(const std::optional<base::Uuid>& workspace) const;
  // False when `workspace` cannot be shown in this window.
  bool SelectPeekWorkspace(const std::optional<base::Uuid>& workspace);
  popup::PopupSplitAvailability GetSplitAvailability() const;
  // Whether `opener`'s tab in this window can take one more pane.
  popup::PopupSplitAvailability SplitAvailabilityFor(
      content::WebContents* opener) const;
  void ShowSplitRejection(popup::PopupSplitAvailability availability);
  void ObserveOpenerPane();
  void DismissOverlayView(bool animate, bool restore_focus);
  void FinishOverlayDismissal(uint64_t generation);
  void RemoveOverlayViewImmediately();
  void CaptureFocusReturnTarget(content::WebContents* opener);
  void ClearFocusReturnTarget();
  void ScheduleFocusRestore();
  void RestoreFocus();
  void UpdateOverlayBounds();
  void OnAppearanceChanged(const appearance::GlassPolicy& policy);
  void ClearRequestMetadata();

  // popup::PopupOverlayService::Observer:
  void OnPopupServiceStateChanged() override;
  void OnPopupServiceWillDetach() override;
  void OnPopupServiceFallbackRequested(
      popup::PopupFallbackReason reason) override;

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<views::View> contents_host_ = nullptr;
  OpenerPaneProvider opener_pane_provider_;
  raw_ptr<views::View> opener_pane_ = nullptr;
  popup::PopupOverlayService service_{this};
  raw_ptr<PopupOverlayView> popup_view_ = nullptr;
  blink::mojom::WindowFeaturesPtr initial_window_features_;
  bool original_user_gesture_ = false;
  // How a fallback reinserts the contents: a popup window, or the foreground
  // tab an automatically peeked target=_blank link would have opened.
  WindowOpenDisposition fallback_disposition_ =
      WindowOpenDisposition::kNewPopup;
  // The Peek opener's Workspace when it was adopted. Its tab binding is gone
  // by the time a closing opener is reported, but the preview keeps that
  // Workspace's website session and must return to it.
  std::optional<base::Uuid> peek_workspace_;
  // A Peek released by its closing opener until the next task inserts it.
  // Owned here so window teardown destroys it before the Profile.
  std::unique_ptr<content::WebContents> pending_peek_;
  // Set while a fallback selects the Peek's Workspace; that tab change is not
  // the user leaving the opener.
  bool selecting_peek_workspace_ = false;
  std::unique_ptr<appearance::AppearanceRuntimeSignalSource>
      appearance_signal_source_;

  base::ScopedObservation<views::View, views::ViewObserver>
      contents_host_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      opener_pane_observation_{this};
  views::ViewTracker focus_return_view_tracker_;
  base::WeakPtr<content::WebContents> focus_return_contents_;
  uint64_t dismissal_generation_ = 0;
  bool dismissal_pending_ = false;
  bool dismissal_restore_focus_ = false;
  base::CallbackListSubscription active_tab_subscription_;
  base::WeakPtrFactory<PopupOverlayController> weak_ptr_factory_{this};
};

}  // namespace ahoi::popup_ui

#endif  // AHOI_BROWSER_UI_POPUP_POPUP_OVERLAY_CONTROLLER_H_
