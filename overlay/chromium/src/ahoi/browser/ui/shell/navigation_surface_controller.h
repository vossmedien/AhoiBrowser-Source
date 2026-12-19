// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_CONTROLLER_H_
#define AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_CONTROLLER_H_

#include <memory>
#include <optional>
#include <string>

#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_runtime_signals.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/shell/navigation_page_identity.h"
#include "ahoi/browser/ui/shell/navigation_surface_state.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/mouse_watcher.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget_observer.h"

namespace views {
class EventMonitor;
class View;
class Widget;
}  // namespace views

class PrefService;

namespace ahoi {

class CommandKeyRevealMonitor;
class NavigationDomainPillView;

// Only a non-modal bubble anchored inside the toolbar owns a navigation
// visibility lease. Page/split child widgets are deliberately excluded.
bool IsToolbarAnchoredNavigationBubble(bool is_modal,
                                       const views::View* anchor_view,
                                       const views::View* toolbar);

// Window-local Views adapter for NavigationSurfaceState. The browser layout
// still owns the ToolbarView bounds; this controller owns only presentation,
// reveal hit testing and interaction leases.
class NavigationSurfaceController final : public gfx::AnimationDelegate,
                                          public views::FocusChangeListener,
                                          public views::MouseWatcherListener,
                                          public ui::EventObserver,
                                          public views::ViewObserver,
                                          public views::WidgetObserver {
 public:
  // BrowserView owns the native ToolbarView background type. This callback
  // updates that painter without making this Views-only controller depend on
  // Chromium's browser UI or replacing its CustomCornersBackground.
  using ApplyBackgroundAppearance =
      base::RepeatingCallback<void(const appearance::SurfaceAppearance&)>;
  using CopyActivePageLinkCallback = base::RepeatingCallback<bool()>;

  NavigationSurfaceController(views::View* host,
                              views::View* top_container,
                              views::View* toolbar,
                              std::u16string reveal_accessible_name,
                              PrefService* prefs = nullptr,
                              ApplyBackgroundAppearance apply_background = {});
  NavigationSurfaceController(const NavigationSurfaceController&) = delete;
  NavigationSurfaceController& operator=(const NavigationSurfaceController&) =
      delete;
  ~NavigationSurfaceController() override;

  // Called after BrowserView's normal layout so the notch tracks the actual
  // content card across resize, sidebar width and split-view changes.
  void Layout(const gfx::Rect& content_card_bounds);

  // Keeps floating navigation visible and interactive while Chromium owns the
  // top container in immersive full screen. Since #113 normal windows stay
  // out of immersive full screen and their row hides as in the window; the
  // lease no longer changes the row's floating look.
  void SetFullscreenActive(bool active);
  bool CanToggleAddressBar() const { return state_.auto_hide_enabled(); }
  bool ToggleAddressBarFromShortcut();
  void ReleaseFullscreenShortcut();

  // Reveal synchronously before native focus eligibility is checked. The
  // returned guard releases the provisional lease after the focus request.
  base::ScopedClosureRunner RevealForOmniboxFocus();
  void SetOmniboxPopupVisible(bool visible);

  // The active page's identity, shown by the domain pill while the row is
  // hidden (#106).
  void SetPageIdentity(const NavigationPageIdentity& identity);
  // A click on the pill reveals the row and runs this to focus the address
  // field.
  void SetFocusLocationCallback(base::RepeatingClosure callback);
  // Whether `point` in the host belongs to the hidden row's handle or to the
  // content card, so that a click must not move the window.
  bool TakesClickAt(const gfx::Point& point) const;
  // Wires the browser-owned safe copy operation to the pill's separate,
  // keyboard-focusable copy control.
  void SetCopyActivePageLinkCallback(
      CopyActivePageLinkCallback callback);

  NavigationSurfaceState::State state_for_testing() const {
    return state_.state();
  }
  size_t observed_child_widget_count_for_testing() const {
    return child_widget_observations_.GetSourcesCount();
  }
  NavigationDomainPillView* domain_pill_for_testing() const {
    return domain_pill_;
  }
  // As if the pointer moved to `screen_point` over the window.
  void MovePointerForTesting(const gfx::Point& screen_point) {
    OnPointerMoved(screen_point);
  }
  views::View* window_level_badge_for_testing() const {
    return window_level_badge_;
  }
  void SetCommandKeyHeldForTesting(bool held) { OnCommandKeyHeldChanged(held); }
  void TapCommandKeyForTesting() { OnCommandKeyTapped(); }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;
  void AnimationCanceled(const gfx::Animation* animation) override;

  // views::FocusChangeListener:
  void OnDidChangeFocus(views::View* focused_before,
                        views::View* focused_now) override;
  void OnFocusManagerDestroying(views::FocusManager* focus_manager) override;

  // views::MouseWatcherListener:
  void MouseMovedOutOfHost() override;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override;
  void OnViewRemovedFromWidget(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // views::WidgetObserver:
  void OnWidgetChildAdded(views::Widget* widget, views::Widget* child) override;
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override;
  void OnWidgetClosing(views::Widget* widget) override;
  void OnWidgetDestroying(views::Widget* widget) override;
  void OnWidgetDestroyed(views::Widget* widget) override;

 private:
  void OnRevealNotchEntered();
  void OnDomainPillPressed();
  void OnDomainPillExited();
  void OnPointerMoved(const gfx::Point& screen_point);
  // Coordinates relative to the browser host.
  bool IsPointerAtTopEdge(const gfx::Point& point) const;
  // The navigation row's layout bounds in the pill's coordinates, where the
  // seam's morph ends (#124).
  gfx::RectF RowBoundsInPill() const;
  bool CommandKeyRevealAllowed() const;
  void OnCommandKeyHeldChanged(bool held);
  void OnCommandKeyTapped();
  void ToggleCommandReveal(bool already_visible,
                           NavigationSurfaceState::Reason reason);
  void StartCommandKeyMonitor();
  void OnStateChanged(NavigationSurfaceState::State state);
  void ApplyVisibilityFraction(double value);
  void AttachToWidget();
  void DetachFromWidget();
  void StartMouseWatcher();
  void UpdateInteractionReasons(views::View* focused_view);
  void UpdateInteractionReasonsForCurrentFocus();
  void ObserveChildWidget(views::Widget* child);
  void RevealImmediately();
  void ReleaseOmniboxFocusRequest();
  void ReleaseInitialPresentationLease();
  void OnAppearancePolicyChanged(const appearance::GlassPolicy& policy);
  void ApplyToolbarAppearance();
  void RefreshNavigationPreferences();
  void UpdateAutoHide();
  // Writes which leases keep a revealed surface open (fritz.box report).
  void RecordLingeringSurfaceDiagnostic();

  raw_ptr<views::View> host_ = nullptr;
  raw_ptr<views::View> top_container_ = nullptr;
  raw_ptr<views::View> toolbar_ = nullptr;
  // The notch's successor: the hidden row's collapsed form (#106).
  raw_ptr<NavigationDomainPillView> domain_pill_ = nullptr;
  gfx::Rect content_card_bounds_;
  std::optional<gfx::Point> last_pointer_screen_point_;
  base::RepeatingClosure focus_location_callback_;
  // Sees pointer moves over the page for the top edge, without taking them.
  std::unique_ptr<views::EventMonitor> top_edge_monitor_;
  // "Im Vordergrund" mark of a window kept in front (window_level_badge.h).
  raw_ptr<views::View> window_level_badge_ = nullptr;
  raw_ptr<views::FocusManager> focus_manager_ = nullptr;
  raw_ptr<PrefService> prefs_ = nullptr;
  ApplyBackgroundAppearance apply_background_appearance_;
  appearance::SurfaceAppearance toolbar_appearance_;
  std::unique_ptr<views::MouseWatcher> mouse_watcher_;
#if BUILDFLAG(IS_MAC)
  std::unique_ptr<CommandKeyRevealMonitor> command_key_monitor_;
#endif
  NavigationSurfaceState state_;
  std::unique_ptr<appearance::AppearanceRuntimeSignalSource>
      appearance_signals_;
  appearance::FloatingNavigationPreferences navigation_preferences_;
  PrefChangeRegistrar navigation_pref_change_registrar_;
  bool reduced_motion_ = false;
  // Diagnostic-only: with --ahoi-motion-hold this stays at the requested
  // visible fraction without scheduling animation frames.
  bool motion_hold_active_ = false;
  int omnibox_focus_requests_ = 0;
  bool omnibox_popup_visible_ = false;
  bool visible_before_command_press_ = false;
  bool command_peek_auto_hiding_ = false;
  gfx::SlideAnimation visibility_animation_{this};
  motion::CompositorTransitionTrace visibility_throughput_trace_;
  base::OneShotTimer initial_presentation_timer_;
  base::OneShotTimer lingering_diagnostic_timer_;
  base::ScopedObservation<views::View, views::ViewObserver> host_observation_{
      this};
  // A bubble or prompt holds its lease through its widget, so its visibility
  // changes must re-evaluate the leases: closing one moves no focus in the
  // browser window and would otherwise leave the surface pinned open.
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      host_widget_observation_{this};
  base::ScopedMultiSourceObservation<views::Widget, views::WidgetObserver>
      child_widget_observations_{this};
  raw_ptr<views::Widget> destroying_child_widget_ = nullptr;
  base::WeakPtrFactory<NavigationSurfaceController> weak_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_NAVIGATION_SURFACE_CONTROLLER_H_
