// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/empty_state/scene_cover.h"
#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/shell/navigation_surface_diagnostics.h"
#include "ahoi/browser/ui/shell/window_level_badge.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "components/prefs/pref_service.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/event_monitor.h"
#include "ui/views/mouse_watcher_view_host.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

#if BUILDFLAG(IS_MAC)
#include "ahoi/browser/ui/shell/command_key_reveal_monitor.h"
#endif

namespace ahoi {

namespace {

// Height of the window's top edge, measured into the content card, where the
// pointer reveals the hidden navigation like hovering the pill (#106).
constexpr int kTopEdgeRevealBand = 3;

}  // namespace

bool IsToolbarAnchoredNavigationBubble(bool is_modal,
                                       const views::View* anchor_view,
                                       const views::View* toolbar) {
  return !is_modal && anchor_view && toolbar && toolbar->Contains(anchor_view);
}

NavigationSurfaceController::NavigationSurfaceController(
    views::View* host,
    views::View* top_container,
    views::View* toolbar,
    std::u16string reveal_accessible_name,
    PrefService* prefs,
    ApplyBackgroundAppearance apply_background)
    : host_(host),
      top_container_(top_container),
      toolbar_(toolbar),
      prefs_(prefs),
      apply_background_appearance_(std::move(apply_background)),
      state_(base::BindRepeating(&NavigationSurfaceController::OnStateChanged,
                                 base::Unretained(this)),
             NavigationSurfaceState::Configuration{
                 .auto_hide_delay =
                     visual_style::kNavigationSurfaceAutoHideDelay}) {
  CHECK(host_);
  CHECK(top_container_);
  CHECK(toolbar_);

  top_container_->SetPaintToLayer();
  top_container_->layer()->SetFillsBoundsOpaquely(false);
  domain_pill_ = host_->AddChildView(std::make_unique<NavigationDomainPillView>(
      base::BindRepeating(&NavigationSurfaceController::OnDomainPillPressed,
                          base::Unretained(this)),
      base::BindRepeating(&NavigationSurfaceController::OnRevealNotchEntered,
                          base::Unretained(this)),
      base::BindRepeating(&NavigationSurfaceController::OnDomainPillExited,
                          base::Unretained(this)),
      std::move(reveal_accessible_name)));
  // Added after the pill so it paints above it; hidden unless the window
  // floats.
  window_level_badge_ =
      host_->AddChildView(window_level::CreateWindowLevelBadge());
  window_level_badge_->SetPaintToLayer();
  window_level_badge_->layer()->SetFillsBoundsOpaquely(false);

  visibility_animation_.SetSlideDuration(
      visual_style::kNavigationSurfaceRevealDuration *
      NavigationMotionSlowdown());
  // A slide applies its curve forward in time in both directions, so this one
  // eases out on the way in and on the way out (#123).
  visibility_animation_.SetTweenType(visual_style::kMotionEnterCurve);
  visibility_animation_.Reset(0.0);
  ApplyVisibilityFraction(0.0);

  appearance_signals_ =
      std::make_unique<appearance::AppearanceRuntimeSignalSource>(
          prefs_, base::BindRepeating(
                      &NavigationSurfaceController::OnAppearancePolicyChanged,
                      base::Unretained(this)));
  OnAppearancePolicyChanged(appearance_signals_->policy());

  if (prefs_) {
    navigation_pref_change_registrar_.Init(prefs_);
    for (const char* pref_name : {
             appearance::kFloatingNavigationAutoHideEnabledPref,
             appearance::kFloatingNavigationRevealNotchEnabledPref,
             appearance::kFloatingNavigationAutoHideDelayMsPref,
         }) {
      if (prefs_->FindPreference(pref_name)) {
        navigation_pref_change_registrar_.Add(
            pref_name,
            base::BindRepeating(
                &NavigationSurfaceController::RefreshNavigationPreferences,
                base::Unretained(this)));
      }
    }
  }
  RefreshNavigationPreferences();
  host_observation_.Observe(host_);
  if (host_->GetWidget()) {
    AttachToWidget();
  }
}

NavigationSurfaceController::~NavigationSurfaceController() {
  DetachFromWidget();
  host_observation_.Reset();
}

void NavigationSurfaceController::Layout(const gfx::Rect& content_card_bounds) {
  // ToolbarView::Init creates the native background after this controller's
  // construction. Reapply the material to that same painter after layout; the
  // callback's setters are no-ops when appearance and geometry are unchanged.
  ApplyToolbarAppearance();
  if (window_level_badge_) {
    window_level_badge_->SetBoundsRect(window_level::WindowLevelBadgeBounds(
        content_card_bounds, *window_level_badge_));
  }
  content_card_bounds_ = content_card_bounds;
  if (!domain_pill_) {
    return;
  }
  // Seam and badge sit where the notch sat, centred at the card's top edge;
  // the view's margin holds their glow and shadow and takes no events.
  const gfx::Size preferred = domain_pill_->GetPreferredSize();
  const int width = std::min(preferred.width(), content_card_bounds.width());
  const int x = content_card_bounds.x() +
                std::max(0, (content_card_bounds.width() - width) / 2);
  domain_pill_->SetBounds(x, content_card_bounds.y(), width,
                          preferred.height());
  if (state_.state() == NavigationSurfaceState::State::kHidden &&
      !visibility_animation_.is_animating()) {
    top_container_->SetVisible(false);
  }
}

void NavigationSurfaceController::SetFullscreenActive(bool active) {
  state_.SetReasonActive(NavigationSurfaceState::Reason::kFullscreen, active);
  ApplyToolbarAppearance();
}

base::ScopedClosureRunner
NavigationSurfaceController::RevealForOmniboxFocus() {
  ++omnibox_focus_requests_;
  // The focus lease starts the reveal; the row slides in as for any other
  // reveal while the address field takes focus at once, so typing starts
  // before the motion ends (#122, review 23 Nov). Only the omnibox popup
  // still needs the row at rest at once (SetOmniboxPopupVisible).
  UpdateInteractionReasons(focus_manager_ ? focus_manager_->GetFocusedView()
                                        : nullptr);
  if (top_container_) {
    top_container_->SetVisible(true);
  }
  return base::ScopedClosureRunner(base::BindOnce(
      &NavigationSurfaceController::ReleaseOmniboxFocusRequest,
      weak_factory_.GetWeakPtr()));
}

void NavigationSurfaceController::ReleaseOmniboxFocusRequest() {
  --omnibox_focus_requests_;
  UpdateInteractionReasons(focus_manager_ ? focus_manager_->GetFocusedView()
                                        : nullptr);
}

void NavigationSurfaceController::SetOmniboxPopupVisible(bool visible) {
  omnibox_popup_visible_ = visible;
  UpdateInteractionReasons(focus_manager_ ? focus_manager_->GetFocusedView()
                                        : nullptr);
  if (visible) {
    RevealImmediately();
  }
}

void NavigationSurfaceController::RevealImmediately() {
  if (!top_container_) {
    return;
  }
  // The separate popup cuts out its editor row. Its native editor must already
  // be opaque, untransformed and interactive when that window is positioned.
  top_container_->SetVisible(true);
  visibility_animation_.Reset(1.0);
  ApplyVisibilityFraction(1.0);
  state_.FinishReveal();
}

void NavigationSurfaceController::OnDidChangeFocus(views::View* focused_before,
                                                   views::View* focused_now) {
  UpdateInteractionReasons(focused_now);
}

void NavigationSurfaceController::OnFocusManagerDestroying(
    views::FocusManager* focus_manager) {
  if (focus_manager_ == focus_manager) {
    focus_manager_ = nullptr;
  }
}

void NavigationSurfaceController::MouseMovedOutOfHost() {
  // A pointer still resting at the top edge keeps the row it revealed.
  if (IsPointerAtTopEdge(display::Screen::Get()->GetCursorScreenPoint())) {
    StartMouseWatcher();
    return;
  }
  state_.SetReasonActive(NavigationSurfaceState::Reason::kRevealNotchHover,
                         false);
  UpdateInteractionReasons(focus_manager_ ? focus_manager_->GetFocusedView()
                                          : nullptr);
}

void NavigationSurfaceController::OnViewAddedToWidget(
    views::View* observed_view) {
  AttachToWidget();
}

void NavigationSurfaceController::OnViewRemovedFromWidget(
    views::View* observed_view) {
  DetachFromWidget();
}

void NavigationSurfaceController::OnViewIsDeleting(views::View* observed_view) {
  DetachFromWidget();
  host_observation_.Reset();
  host_ = nullptr;
  top_container_ = nullptr;
  toolbar_ = nullptr;
  domain_pill_ = nullptr;
  window_level_badge_ = nullptr;
}

void NavigationSurfaceController::OnWidgetChildAdded(views::Widget* widget,
                                                     views::Widget* child) {
  ObserveChildWidget(child);
}

void NavigationSurfaceController::OnWidgetVisibilityChanged(
    views::Widget* widget,
    bool visible) {
  if (child_widget_observations_.IsObservingSource(widget)) {
    UpdateInteractionReasonsForCurrentFocus();
  }
}

void NavigationSurfaceController::OnWidgetClosing(views::Widget* widget) {
  if (child_widget_observations_.IsObservingSource(widget)) {
    UpdateInteractionReasonsForCurrentFocus();
  }
}

void NavigationSurfaceController::OnWidgetDestroying(views::Widget* widget) {
  if (child_widget_observations_.IsObservingSource(widget)) {
    child_widget_observations_.RemoveObservation(widget);
    // It is still listed as a child here. Observing it again would extend the
    // very notification that is running, which then never ends.
    const base::AutoReset<raw_ptr<views::Widget>> destroying(
        &destroying_child_widget_, widget);
    UpdateInteractionReasonsForCurrentFocus();
  }
}

void NavigationSurfaceController::OnWidgetDestroyed(views::Widget* widget) {
  // A focus or hover update between OnWidgetDestroying and this point may
  // have observed the child again while it was still listed. Drop it before
  // it is freed, or the window's teardown removes an observer from freed
  // memory.
  if (child_widget_observations_.IsObservingSource(widget)) {
    child_widget_observations_.RemoveObservation(widget);
  }
}

void NavigationSurfaceController::OnRevealNotchEntered() {
  if (!navigation_preferences_.reveal_notch_enabled ||
      !navigation_preferences_.auto_hide_enabled) {
    return;
  }
  StartMouseWatcher();
  state_.SetReasonActive(NavigationSurfaceState::Reason::kRevealNotchHover,
                         true);
}

void NavigationSurfaceController::OnDomainPillExited() {
  // The pill took the click while the pointer stayed on it; now it gives the
  // row back its events.
  ApplyVisibilityFraction(visibility_animation_.GetCurrentValue());
}

void NavigationSurfaceController::OnDomainPillPressed() {
  // The pill stands for the address field: a click reveals the row and
  // focuses the field, as the address shortcut does.
  OnRevealNotchEntered();
  if (focus_location_callback_) {
    focus_location_callback_.Run();
  }
  // Clicks after this one belong to the revealed row.
  if (domain_pill_) {
    domain_pill_->Disengage();
    ApplyVisibilityFraction(visibility_animation_.GetCurrentValue());
  }
}

void NavigationSurfaceController::SetPageIdentity(
    const NavigationPageIdentity& identity) {
  if (domain_pill_) {
    domain_pill_->SetIdentity(identity);
  }
}

void NavigationSurfaceController::SetFocusLocationCallback(
    base::RepeatingClosure callback) {
  focus_location_callback_ = std::move(callback);
}

bool NavigationSurfaceController::IsPointerAtTopEdge(
    const gfx::Point& screen_point) const {
  if (!host_ || !host_->GetWidget() || content_card_bounds_.IsEmpty()) {
    return false;
  }
  gfx::Point point = screen_point;
  views::View::ConvertPointFromScreen(host_, &point);
  if (point.x() < content_card_bounds_.x() ||
      point.x() >= content_card_bounds_.right()) {
    return false;
  }
  // The band along the card's top edge, and the window's own top edge (the
  // display's in fullscreen). The titlebar band in between, with the window
  // controls and the drag area, stays out.
  const bool at_window_top = point.y() >= 0 && point.y() < kTopEdgeRevealBand;
  const bool at_card_top =
      point.y() >= content_card_bounds_.y() - kTopEdgeRevealBand &&
      point.y() < content_card_bounds_.y() + kTopEdgeRevealBand;
  return at_window_top || at_card_top;
}

void NavigationSurfaceController::OnEvent(const ui::Event& event) {
  OnPointerMoved(display::Screen::Get()->GetCursorScreenPoint());
}

void NavigationSurfaceController::OnPointerMoved(
    const gfx::Point& screen_point) {
  if (state_.state() != NavigationSurfaceState::State::kHidden ||
      !IsPointerAtTopEdge(screen_point)) {
    return;
  }
  OnRevealNotchEntered();
}

bool NavigationSurfaceController::CommandKeyRevealAllowed() const {
  return navigation_preferences_.reveal_notch_enabled &&
         navigation_preferences_.auto_hide_enabled;
}

void NavigationSurfaceController::OnCommandKeyHeldChanged(bool held) {
  // Local AppKit events arrive on the browser's main thread, which also owns
  // this state machine. The Command lease mirrors the reveal notch's
  // preferences, but releasing it always applies so a preference change
  // during the key press cannot pin the surface.
  if (TracesCommandKey()) {
    LOG(WARNING) << "ahoi-command-key held=" << held
                 << " allowed=" << CommandKeyRevealAllowed();
  }
  if (held && !CommandKeyRevealAllowed()) {
    return;
  }
  if (held &&
      !state_.IsReasonActive(NavigationSurfaceState::Reason::kCommandHeld)) {
    visible_before_command_press_ =
        state_.state() != NavigationSurfaceState::State::kHidden;
  }
  state_.SetReasonActive(NavigationSurfaceState::Reason::kCommandHeld, held);
}

void NavigationSurfaceController::OnCommandKeyTapped() {
  if (TracesCommandKey()) {
    LOG(WARNING) << "ahoi-command-key tap allowed=" << CommandKeyRevealAllowed()
                 << " toggled="
                 << state_.IsReasonActive(
                        NavigationSurfaceState::Reason::kCommandToggled)
                 << " visible_before=" << visible_before_command_press_;
  }
  if (!CommandKeyRevealAllowed()) {
    return;
  }
  // Hold reveals for as long as Command is down; a tap toggles. It closes
  // whatever was already open, unless focus or a prompt still needs the
  // surface: RequestHide() refuses that.
  if (state_.IsReasonActive(NavigationSurfaceState::Reason::kCommandToggled) ||
      visible_before_command_press_) {
    state_.SetReasonActive(NavigationSurfaceState::Reason::kCommandToggled,
                           false);
    state_.SetReasonActive(NavigationSurfaceState::Reason::kCommandHeld, false);
    state_.RequestHide();
    return;
  }
  state_.SetReasonActive(NavigationSurfaceState::Reason::kCommandToggled, true);
}

void NavigationSurfaceController::StartCommandKeyMonitor() {
#if BUILDFLAG(IS_MAC)
  if (command_key_monitor_ || !host_ || !host_->GetWidget()) {
    return;
  }
  command_key_monitor_ = std::make_unique<CommandKeyRevealMonitor>(
      host_->GetWidget()->GetNativeWindow(),
      base::BindRepeating(
          &NavigationSurfaceController::OnCommandKeyHeldChanged,
          weak_factory_.GetWeakPtr()),
      base::BindRepeating(&NavigationSurfaceController::OnCommandKeyTapped,
                          weak_factory_.GetWeakPtr()));
#endif
}

gfx::RectF NavigationSurfaceController::RowBoundsInPill() const {
  // Layout bounds only: the row's slide and the pill's own morph transform
  // must not feed back into the target.
  gfx::Rect row = toolbar_->bounds();
  for (const views::View* view = toolbar_->parent(); view && view != host_;
       view = view->parent()) {
    row.Offset(view->bounds().OffsetFromOrigin());
  }
  row.Offset(-domain_pill_->bounds().OffsetFromOrigin());
  return gfx::RectF(row);
}

void NavigationSurfaceController::AttachToWidget() {
  if (!host_ || !host_->GetWidget()) {
    return;
  }
  StartCommandKeyMonitor();
  // The empty window's sail scene lies above all Views drawing: it leaves
  // the navigation row, the pill and the badge out.
  empty_state::AddSceneCover(top_container_);
  empty_state::AddSceneCover(domain_pill_);
  empty_state::AddSceneCover(window_level_badge_);
  if (!top_edge_monitor_) {
    // Watches moves over the page without taking them, so the page keeps
    // every event at its top edge.
    top_edge_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, host_->GetWidget()->GetNativeWindow(),
        {ui::EventType::kMouseMoved});
  }
  if (!host_widget_observation_.IsObserving()) {
    host_widget_observation_.Observe(host_->GetWidget());
  }
  if (focus_manager_) {
    return;
  }
  focus_manager_ = host_->GetWidget()->GetFocusManager();
  if (focus_manager_) {
    focus_manager_->AddFocusChangeListener(this);
  }

  // Give users a short, predictable initial look at the controls before the
  // first automatic hide. This lease is independent from later hover/focus.
  state_.SetReasonActive(
      NavigationSurfaceState::Reason::kKeyboardOrOmniboxFocus, true);
  initial_presentation_timer_.Start(
      FROM_HERE, base::Seconds(1), this,
      &NavigationSurfaceController::ReleaseInitialPresentationLease);
}

void NavigationSurfaceController::DetachFromWidget() {
#if BUILDFLAG(IS_MAC)
  command_key_monitor_.reset();
#endif
  top_edge_monitor_.reset();
  child_widget_observations_.RemoveAllObservations();
  host_widget_observation_.Reset();
  initial_presentation_timer_.Stop();
  if (mouse_watcher_) {
    mouse_watcher_->Stop();
  }
  if (focus_manager_) {
    focus_manager_->RemoveFocusChangeListener(this);
    focus_manager_ = nullptr;
  }
}

void NavigationSurfaceController::StartMouseWatcher() {
  if (!host_ || !host_->GetWidget() || !toolbar_) {
    return;
  }
  if (!mouse_watcher_) {
    mouse_watcher_ = std::make_unique<views::MouseWatcher>(
        std::make_unique<views::MouseWatcherViewHost>(toolbar_,
                                                      gfx::Insets::VH(8, 8)),
        this);
  }
  mouse_watcher_->Start(host_->GetWidget()->GetNativeWindow());
}

void NavigationSurfaceController::UpdateInteractionReasons(
    views::View* focused_view) {
  const bool toolbar_focused =
      toolbar_ && focused_view && toolbar_->Contains(focused_view);
  state_.SetReasonActive(
      NavigationSurfaceState::Reason::kKeyboardOrOmniboxFocus,
      toolbar_focused || omnibox_focus_requests_ > 0);

  bool has_toolbar_bubble = omnibox_popup_visible_;
  bool has_modal_prompt = false;
  if (host_ && host_->GetWidget()) {
    for (views::Widget* widget : views::Widget::GetAllChildWidgets(
             host_->GetWidget()->GetNativeView())) {
      if (widget == host_->GetWidget() || widget == destroying_child_widget_) {
        continue;
      }
      if (widget->IsClosed()) {
        continue;  // Closing: never start observing a widget about to go.
      }
      ObserveChildWidget(widget);
      if (!widget->IsVisible()) {
        continue;
      }
      const bool is_modal = widget->IsModal();
      has_modal_prompt |= is_modal;
      views::WidgetDelegate* const widget_delegate = widget->widget_delegate();
      views::BubbleDialogDelegate* const bubble_delegate =
          widget_delegate ? widget_delegate->AsBubbleDialogDelegate() : nullptr;
      has_toolbar_bubble |= IsToolbarAnchoredNavigationBubble(
          is_modal,
          bubble_delegate ? bubble_delegate->GetAnchorView() : nullptr,
          toolbar_);
    }
  }
  state_.SetReasonActive(NavigationSurfaceState::Reason::kToolbarBubble,
                         has_toolbar_bubble);
  state_.SetReasonActive(NavigationSurfaceState::Reason::kAuthPrompt,
                         has_modal_prompt);
}

void NavigationSurfaceController::RecordLingeringSurfaceDiagnostic() {
  // A pinned surface stays up on purpose and needs no explanation.
  if (state_.state() == NavigationSurfaceState::State::kHidden || !toolbar_ ||
      !state_.auto_hide_enabled()) {
    return;
  }
  std::string line = base::NumberToString(
      base::Time::Now().InMillisecondsSinceUnixEpoch());
  line += " visible leases=";
  for (int i = 0;
       i < static_cast<int>(NavigationSurfaceState::Reason::kCount); ++i) {
    const auto reason = static_cast<NavigationSurfaceState::Reason>(i);
    if (state_.IsReasonActive(reason)) {
      line += NavigationSurfaceReasonName(reason);
      line += ',';
    }
  }
  views::View* const focused =
      focus_manager_ ? focus_manager_->GetFocusedView() : nullptr;
  line += " focus=";
  line += focused ? focused->GetClassName() : std::string_view("none");
  line += toolbar_->Contains(focused) ? " in-toolbar" : "";
  line += " omnibox-requests=" + base::NumberToString(omnibox_focus_requests_);
  line += omnibox_popup_visible_ ? " popup" : "";
  line += state_.IsAutoHideScheduled() ? " hide-scheduled" : "";
  if (host_ && host_->GetWidget()) {
    for (views::Widget* widget : views::Widget::GetAllChildWidgets(
             host_->GetWidget()->GetNativeView())) {
      if (widget == host_->GetWidget() || !widget->IsVisible()) {
        continue;
      }
      line += " widget=" + widget->GetName();
      line += widget->IsModal() ? "(modal)" : "";
    }
  }
  AppendNavigationSurfaceDiagnostic(std::move(line));
  // Keep sampling a surface that stays up, at a rate a log can afford.
  lingering_diagnostic_timer_.Start(
      FROM_HERE, base::Seconds(30),
      base::BindOnce(
          &NavigationSurfaceController::RecordLingeringSurfaceDiagnostic,
          weak_factory_.GetWeakPtr()));
}

void NavigationSurfaceController::UpdateInteractionReasonsForCurrentFocus() {
  UpdateInteractionReasons(focus_manager_ ? focus_manager_->GetFocusedView()
                                          : nullptr);
}

void NavigationSurfaceController::ObserveChildWidget(views::Widget* child) {
  if (!child_widget_observations_.IsObservingSource(child)) {
    child_widget_observations_.AddObservation(child);
  }
}

void NavigationSurfaceController::ReleaseInitialPresentationLease() {
  UpdateInteractionReasonsForCurrentFocus();
}

void NavigationSurfaceController::OnAppearancePolicyChanged(
    const appearance::GlassPolicy& policy) {
  if (!toolbar_) {
    return;
  }
  toolbar_appearance_ = appearance::ResolveHostedSurfaceAppearance(
      appearance::SurfaceRole::kFloatingNavigation,
      appearance::SurfaceHost::kOverWebContent, policy,
      appearance::IsNativeBackdropAvailable());
  ApplyToolbarAppearance();
  if (domain_pill_) {
    domain_pill_->SetMaterial(toolbar_appearance_);
  }
  reduced_motion_ = policy.reduced_motion;
  state_.SetReducedMotion(reduced_motion_);
  if (reduced_motion_) {
    const double target =
        state_.state() == NavigationSurfaceState::State::kHidden ? 0.0 : 1.0;
    visibility_animation_.Reset(target);
    ApplyVisibilityFraction(target);
  }
}

void NavigationSurfaceController::ApplyToolbarAppearance() {
  if (!toolbar_) {
    return;
  }
  // Full screen keeps the floating row's look: Ahoi windows no longer use
  // Chromium's immersive toolbar (#113).
  const auto& surface = toolbar_appearance_;
  toolbar_->SetPaintToLayer();
  appearance::ApplySurfaceLayerAppearance(toolbar_->layer(), surface);
  // Layout reapplies this, so the blur bounds follow every resize.
  appearance::ClipBackdropToRoundedBounds(toolbar_->layer(), surface);
  // ToolbarView retains Chromium's CustomCornersBackground, whose native
  // cutouts can expose pixels even while the fullscreen material is opaque.
  // Material opacity must never assert whole-layer coverage for that painter.
  toolbar_->layer()->SetFillsBoundsOpaquely(false);
  if (apply_background_appearance_) {
    apply_background_appearance_.Run(surface);
  }
}

void NavigationSurfaceController::RefreshNavigationPreferences() {
  navigation_preferences_ =
      prefs_ ? appearance::GetFloatingNavigationPreferences(*prefs_)
             : appearance::FloatingNavigationPreferences();
  state_.SetAutoHideDelay(navigation_preferences_.auto_hide_delay);
  state_.SetAutoHideEnabled(navigation_preferences_.auto_hide_enabled);
  if (!CommandKeyRevealAllowed()) {
    state_.SetReasonActive(NavigationSurfaceState::Reason::kCommandToggled,
                           false);
  }
  ApplyVisibilityFraction(visibility_animation_.GetCurrentValue());
}

}  // namespace ahoi
