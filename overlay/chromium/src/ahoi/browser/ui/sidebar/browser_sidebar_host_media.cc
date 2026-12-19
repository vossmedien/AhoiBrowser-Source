// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/ui/appearance/appearance_policy.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/appearance/sidebar_page_tint.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/media/media_mini_player_view.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_overlay_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_edge_reveal_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_presentation_state.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/alert/tab_alert_controller.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

media_ui::MediaMiniPlayerStrings GetLocalizedMiniPlayerStrings() {
  return {
      .accessible_name =
          l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_MINI_PLAYER_NAME),
      .play = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_PLAY),
      .pause = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_PAUSE),
      .mute = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_MUTE),
      .unmute = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_UNMUTE),
      .picture_in_picture =
          l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_ENTER_PICTURE_IN_PICTURE),
      .exit_picture_in_picture =
          l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_EXIT_PICTURE_IN_PICTURE),
      .previous_source =
          l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_PREVIOUS_SOURCE),
      .next_source = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_NEXT_SOURCE),
      .expand = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_EXPAND),
      .collapse = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_COLLAPSE),
      .seek = l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_SEEK),
  };
}

}  // namespace

std::unique_ptr<SidebarMediaOverlayView>
BrowserSidebarHostView::CreateMiniPlayerOverlay(
    std::unique_ptr<views::ScrollView> scroll_view,
    views::View* scroll_bottom_inset) {
  mini_player_service_ = std::make_unique<MediaMiniPlayerService>();
  mini_player_adapter_ =
      std::make_unique<MediaMiniPlayerChromiumAdapter>(*mini_player_service_);

  auto mini_player = media_ui::MediaMiniPlayerViewFactory::Create(
      *mini_player_service_, this, GetLocalizedMiniPlayerStrings(),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const MediaMiniPlayerSourceId& source_id) {
            return host ? host->GetMiniPlayerFavicon(source_id)
                        : ui::ImageModel();
          },
          weak_ptr_factory_.GetWeakPtr()));
  mini_player_view_ = mini_player.get();
  mini_player_view_->SetViewMode(
      IsMiniPlayerExpanded(*browser_->GetProfile()->GetPrefs())
          ? media_ui::MediaMiniPlayerView::ViewMode::kExpanded
          : media_ui::MediaMiniPlayerView::ViewMode::kCompact);

  auto overlay = std::make_unique<SidebarMediaOverlayView>(
      std::move(scroll_view), std::move(mini_player), scroll_bottom_inset);
  scroll_view_ = overlay->scroll_view();
  return overlay;
}

void BrowserSidebarHostView::OnMiniPlayerExpandedChanged(bool expanded) {
  (void)SetMiniPlayerExpanded(browser_->GetProfile()->GetPrefs(), expanded);
}

void BrowserSidebarHostView::OnAppearanceChanged(
    const appearance::GlassPolicy& policy) {
  reduced_motion_ = policy.reduced_motion;
  if (tree_view_) {
    tree_view_->SetReducedMotion(reduced_motion_);
  }
  high_contrast_ = policy.high_contrast;
  reduced_transparency_ = policy.system_reduce_transparency;
  if (reduced_motion_) {
    if (auto* slide = OpenTabsSelectionSlide(open_tabs_container_)) {
      slide->Move(nullptr, nullptr, false);
    }
    CancelWorkspaceTransition();
  }
  // Docked, the Sidebar rests on the window's native Liquid Glass backdrop
  // and paints only a thin milky veil: frame and Sidebar read as one
  // continuous pane, and no second (compositor) blur muddies the glass.
  // Floating, it hovers over the content card and uses compositor glass.
  const bool floating =
      GetPresentationMode(*browser_->GetProfile()->GetPrefs()) !=
      SidebarPresentationMode::kDocked;
  const bool native_glass = appearance::IsNativeBackdropAvailable();
  const appearance::SurfaceAppearance surface =
      appearance::ResolveHostedSurfaceAppearance(
          appearance::SurfaceRole::kSidebar,
          appearance::DefaultHostForRole(appearance::SurfaceRole::kSidebar,
                                         floating),
          policy, native_glass);
  surface_corner_radius_ = surface.corner_radius;
  appearance::ApplySurfaceAppearance(
      this, surface, appearance::SurfaceCornerOwnership::kCaller);
  // This surface is rounded in floating mode. Even an opaque theme must keep
  // transparent corner pixels truthful to CoreAnimation; otherwise the layer
  // can substitute the browser background while scrolling or dragging.
  layer()->SetFillsBoundsOpaquely(false);

  // The host owns the only full-size surface. Its scroll/tree children stay
  // transparent, while the overlay resolves its own semantic material.
  if (scroll_view_) {
    scroll_view_->SetBackgroundColor(std::nullopt);
  }
  if (tree_view_) {
    tree_view_->SetBackground(nullptr);
  }
  if (mini_player_view_) {
    mini_player_view_->SetSurfaceAppearance(
        appearance::ResolveHostedSurfaceAppearance(
            appearance::SurfaceRole::kMiniPlayer,
            appearance::DefaultHostForRole(
                appearance::SurfaceRole::kMiniPlayer, floating),
            policy, native_glass));
  }
  // Semantic base colors and accessibility policy changed. Snap to the newly
  // resolved endpoint instead of blending through an obsolete theme.
  RefreshPageTint(/*allow_animation=*/false);
  RefreshSpaceTheme(/*animate=*/false);
  SchedulePaint();
}

// V8 (#39): the active Space's gradient, resolved against this sidebar's own
// surface and text colours. A Space switch or an edit crossfades; a new
// appearance snaps, like the page tint above. Single-colour Workspaces also
// project their accent through the sidebar tree for the Top-Aura wash, badge,
// active tab pills, divider and bottom dots.
void BrowserSidebarHostView::RefreshSpaceTheme(bool animate) {
  std::optional<themes::SpaceTheme> theme;
  std::optional<SkColor> workspace_accent;
  std::optional<base::Uuid> active_workspace =
      session_bridge_ && browser_
          ? session_bridge_->GetActiveWorkspaceForWindow(browser_)
          : std::nullopt;
  if (!active_workspace.has_value() && controller_) {
    active_workspace = controller_->view_model().workspace_id();
  }
  if (const tab_tree::Workspace* workspace =
          active_workspace.has_value() && workspace_service_
              ? FindWorkspace(*active_workspace)
              : nullptr) {
    theme = themes::StoredSpaceTheme(workspace->theme, workspace->accent_argb);
    workspace_accent =
        theme.has_value()
            ? theme->accent()
            : (workspace->accent_argb.has_value()
                   ? static_cast<SkColor>(*workspace->accent_argb)
                   : visual_style::kDefaultAccent);
  }
  appearance::SetSidebarWorkspaceAccentForView(this, workspace_accent,
                                               high_contrast_);
  // The edge hint of a hidden sidebar shines in the same Space colour (#106).
  SetSidebarEdgeHintAppearance(this, workspace_accent, reduced_motion_);
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider || !appearance_signal_source_) {
    space_theme_.Show(std::nullopt, {}, high_contrast_, /*animate=*/false);
    return;
  }
  const appearance::SurfaceAppearance surface =
      appearance::AppearanceResolver::Resolve(
          appearance::SurfaceRole::kSidebar,
          appearance_signal_source_->policy());
  // The gradient replaces the (possibly translucent) surface fill, so the
  // rows sit on the opaque colour of that surface.
  space_theme_.Show(
      theme,
      {.background = SkColorSetA(
           color_provider->GetColor(surface.background_color),
           SK_AlphaOPAQUE),
       .primary_text = color_provider->GetColor(visual_style::kText),
       .secondary_text = color_provider->GetColor(visual_style::kMutedText)},
      high_contrast_, animate && !reduced_motion_);
}

void BrowserSidebarHostView::RefreshPageTint(bool allow_animation) {
  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  const bool enabled = appearance::IsSidebarPageTintEnabled(*prefs);
  content::WebContents* const contents =
      enabled && !high_contrast_ && tab_strip_model_
          ? tab_strip_model_->GetActiveWebContents()
          : nullptr;
  if (web_contents() != contents) {
    Observe(contents);
  }

  std::optional<SkColor> sidebar_background_color;
  std::optional<SkColor> sidebar_foreground_color;
  std::optional<SkColor> sidebar_muted_foreground_color;
  if (const ui::ColorProvider* const color_provider = GetColorProvider();
      color_provider && appearance_signal_source_) {
    const appearance::SurfaceAppearance surface =
        appearance::AppearanceResolver::Resolve(
            appearance::SurfaceRole::kSidebar,
            appearance_signal_source_->policy());
    sidebar_background_color =
        color_provider->GetColor(surface.background_color);
    // Guard both primary titles and the weaker metadata/icon token painted
    // directly over this surface. The weakest relevant token determines the
    // maximum safe tint strength.
    sidebar_foreground_color = color_provider->GetColor(visual_style::kText);
    sidebar_muted_foreground_color =
        color_provider->GetColor(visual_style::kMutedText);
  }

  const std::optional<SkColor> theme_color =
      contents ? contents->GetThemeColor() : std::nullopt;
  std::optional<SkColor> favicon_color;
  const bool needs_favicon_color =
      contents &&
      (!theme_color.has_value() ||
       !appearance::IsUsefulSidebarPageBrandColor(*theme_color,
                                                  sidebar_background_color));
  if (needs_favicon_color) {
    // The driver exposes only the favicon already accepted for the current
    // committed entry. Reading it here triggers no fetch, navigation, or page
    // capture. Cached by bitmap generation ID so repeated tab switches and
    // metadata updates avoid rerunning downsampling + KMeans on the UI thread.
    favicon::ContentFaviconDriver* const favicon_driver =
        favicon::ContentFaviconDriver::FromWebContents(contents);
    if (favicon_driver && favicon_driver->FaviconIsValid()) {
      favicon_color = runtime_refresh_.favicon_color_cache.Extract(
          favicon_driver->GetFavicon().AsBitmap());
    }
  }
  const std::optional<SkColor> resolved_tint =
      appearance::ResolveSidebarPageTint(
          enabled, high_contrast_, theme_color, favicon_color,
          sidebar_background_color, sidebar_foreground_color,
          reduced_transparency_, sidebar_muted_foreground_color);
  sidebar_tint_transition_.SetTarget(
      resolved_tint, allow_animation && !reduced_motion_ && !high_contrast_);
}

void BrowserSidebarHostView::DidChangeThemeColor() {
  RefreshPageTint();
}

void BrowserSidebarHostView::WebContentsDestroyed() {
  // WebContentsObserver clears its binding after this notification. Avoid
  // consulting a WebContents while it is tearing down; the next tab-model
  // selection notification attaches the replacement.
  sidebar_tint_transition_.Reset(std::nullopt);
}

void BrowserSidebarHostView::OnSidebarTintTransitionUpdated() {
  SchedulePaint();
}

void BrowserSidebarHostView::OnPaint(gfx::Canvas* canvas) {
  views::View::OnPaint(canvas);
  const gfx::RectF bounds(GetLocalBounds());
  space_theme_.Paint(canvas, bounds, surface_corner_radius_);
  // The gradient's contrast is checked for the rows on it alone; a page
  // tint or single-colour wash on top could undo that.
  if (space_theme_.HasGradient()) {
    return;
  }
  const std::optional<SkColor> tint_color =
      sidebar_tint_transition_.current_color();
  std::optional<appearance::SidebarWorkspaceWash> workspace_wash;
  const std::optional<SkColor> workspace_accent =
      appearance::GetSidebarWorkspaceAccentForView(this);
  if (workspace_accent.has_value() && GetColorProvider() &&
      appearance_signal_source_) {
    const ui::ColorProvider* const colors = GetColorProvider();
    const appearance::SurfaceAppearance surface =
        appearance::AppearanceResolver::Resolve(
            appearance::SurfaceRole::kSidebar,
            appearance_signal_source_->policy());
    workspace_wash = appearance::ResolveSidebarWorkspaceWash(
        *workspace_accent, colors->GetColor(surface.background_color),
        colors->GetColor(visual_style::kText),
        colors->GetColor(visual_style::kMutedText), high_contrast_,
        reduced_transparency_, tint_color);
  }
  if (reduced_transparency_ && workspace_wash.has_value()) {
    // Opaque mode already pre-blends any active page tint into the wash stops.
    appearance::PaintSidebarWorkspaceWash(canvas, bounds,
                                          surface_corner_radius_,
                                          *workspace_wash);
    return;
  }
  if (tint_color.has_value()) {
    cc::PaintFlags tint;
    tint.setAntiAlias(true);
    tint.setStyle(cc::PaintFlags::kFill_Style);
    tint.setColor(*tint_color);
    canvas->DrawRoundRect(bounds, surface_corner_radius_, tint);
  }
  if (workspace_wash.has_value()) {
    appearance::PaintSidebarWorkspaceWash(canvas, bounds,
                                          surface_corner_radius_,
                                          *workspace_wash);
  }
}

void BrowserSidebarHostView::RefreshMediaTrackers() {
  if (!tab_strip_model_) {
    media_state_subscriptions_.clear();
    media_trackers_.clear();
    RefreshMiniPlayerSources();
    return;
  }

  std::set<int> live_handles;
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (!tab) {
      continue;
    }
    const int handle = tab->GetHandle().raw_value();
    live_handles.insert(handle);
    auto [it, inserted] = media_trackers_.try_emplace(handle, nullptr);
    if (inserted) {
      it->second = std::make_unique<AhoiMediaStateTracker>(tab->GetContents());
      media_state_subscriptions_.insert_or_assign(
          handle, it->second->AddStateChangedCallback(base::BindRepeating(
                      &BrowserSidebarHostView::OnTrackedMediaStateChanged,
                      weak_ptr_factory_.GetWeakPtr())));
    } else if (!it->second->IsTracking(tab->GetContents())) {
      it->second->SetWebContents(tab->GetContents());
    }
  }

  for (auto it = media_trackers_.begin(); it != media_trackers_.end();) {
    if (!live_handles.contains(it->first)) {
      media_state_subscriptions_.erase(it->first);
      it = media_trackers_.erase(it);
    } else {
      ++it;
    }
  }
  RefreshMiniPlayerSources();
}

std::string BrowserSidebarHostView::GetMiniPlayerSourceId(
    tabs::TabInterface* tab) const {
  return tab ? base::NumberToString(tab->GetHandle().raw_value())
             : std::string();
}

ui::ImageModel BrowserSidebarHostView::GetMiniPlayerFavicon(
    const MediaMiniPlayerSourceId& source_id) const {
  if (!tab_strip_model_) {
    return ui::ImageModel();
  }
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (tab && GetMiniPlayerSourceId(tab) == source_id) {
      return GetLiveTabFavicon(tab);
    }
  }
  return ui::ImageModel();
}

void BrowserSidebarHostView::RefreshMiniPlayerSources() {
  if (!mini_player_adapter_) {
    mini_player_tab_handles_.clear();
    return;
  }
  if (!tab_strip_model_) {
    for (const int handle : mini_player_tab_handles_) {
      mini_player_adapter_->UnregisterWebContents(base::NumberToString(handle));
    }
    mini_player_tab_handles_.clear();
    return;
  }

  std::set<int> live_handles;
  int presentation_order = 0;
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (!tab || !tab->GetContents()) {
      continue;
    }
    const int handle = tab->GetHandle().raw_value();
    const std::string source_id = GetMiniPlayerSourceId(tab);
    live_handles.insert(handle);
    if (!mini_player_adapter_->IsRegistered(source_id)) {
      mini_player_adapter_->RegisterWebContents(source_id, tab->GetContents(),
                                                presentation_order);
    } else {
      mini_player_adapter_->UpdateWebContents(source_id, tab->GetContents(),
                                              presentation_order);
    }
    ++presentation_order;
  }

  for (auto it = mini_player_tab_handles_.begin();
       it != mini_player_tab_handles_.end();) {
    if (!live_handles.contains(*it)) {
      mini_player_adapter_->UnregisterWebContents(base::NumberToString(*it));
      it = mini_player_tab_handles_.erase(it);
    } else {
      ++it;
    }
  }
  mini_player_tab_handles_.insert(live_handles.begin(), live_handles.end());
  if (mini_player_view_) {
    // Favicon updates are tab presentation changes, not MediaSession changes.
    // Refreshing the decoration here keeps navigation and discarded/restored
    // WebContents truthful without perturbing player state or source choice.
    mini_player_view_->RefreshSourceDecoration();
  }
}

void BrowserSidebarHostView::OnTrackedMediaStateChanged(const AhoiMediaState&) {
  ScheduleRuntimePresentationRefresh();
}

std::optional<tabs::TabAlert> BrowserSidebarHostView::GetMediaAlertForTab(
    tabs::TabInterface* tab) const {
  if (!tab) {
    return std::nullopt;
  }
  const auto tracker = media_trackers_.find(tab->GetHandle().raw_value());
  if (tracker != media_trackers_.end() &&
      tracker->second->state().capture_activity.primary_activity.has_value()) {
    return tracker->second->state().capture_activity.primary_activity;
  }
  if (mini_player_service_) {
    const MediaMiniPlayerSourceId source_id = GetMiniPlayerSourceId(tab);
    const auto source = std::ranges::find_if(
        mini_player_service_->state().sources,
        [&source_id](const MediaMiniPlayerSource& candidate) {
          return candidate.id == source_id;
        });
    if (source != mini_player_service_->state().sources.end()) {
      // WebContents::IsCurrentlyAudible() intentionally turns false while a
      // playing tab is muted. MediaSession playback keeps the muted indicator
      // truthful after Chromium's short "recently audible" grace period.
      const std::optional<tabs::TabAlert> alert =
          GetSidebarMediaAlertForSession(
              source->playback == MediaMiniPlayerPlaybackState::kPlaying,
              source->is_muted, source->is_in_picture_in_picture,
              source->IsRelevant());
      if (alert.has_value()) {
        return alert;
      }
    }
  }
  return tracker == media_trackers_.end()
             ? std::nullopt
             : tracker->second->state().primary_alert;
}

ui::ImageModel BrowserSidebarHostView::GetMediaIndicatorForTab(
    tabs::TabInterface* tab) const {
  return GetSidebarMediaIndicator(GetMediaAlertForTab(tab));
}

std::u16string BrowserSidebarHostView::GetTabAlertStatusText(
    tabs::TabInterface* tab) const {
  const std::optional<tabs::TabAlert> alert = GetMediaAlertForTab(tab);
  return alert.has_value()
             ? tabs::TabAlertController::GetTabAlertStateText(*alert)
             : std::u16string();
}

}  // namespace ahoi::sidebar
