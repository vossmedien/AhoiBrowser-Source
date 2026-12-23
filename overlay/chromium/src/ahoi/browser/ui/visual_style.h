// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_VISUAL_STYLE_H_
#define AHOI_BROWSER_UI_VISUAL_STYLE_H_

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "base/time/time.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"

namespace ahoi::visual_style {

// A small semantic layer keeps Ahoi chrome visually coherent without freezing
// it to one hard-coded palette. These IDs deliberately point at Chromium's
// semantic ColorProvider roles instead of concrete RGB values. ColorProvider
// resolves them for light, dark, high-contrast and Chrome-theme contexts. A
// future Ahoi theme mixer can override the same roles centrally without
// changing any component implementation.
inline constexpr ui::ColorId kChromeSurface = ui::kColorSysSurface2;
inline constexpr ui::ColorId kRaisedSurface = ui::kColorSysSurface3;
inline constexpr ui::ColorId kSelectedSurface = ui::kColorSysSurface4;
inline constexpr ui::ColorId kAccent = ui::kColorSysPrimary;
inline constexpr ui::ColorId kText = ui::kColorSysOnSurface;
inline constexpr ui::ColorId kMutedText = ui::kColorSysOnSurfaceSubtle;
inline constexpr ui::ColorId kDivider = ui::kColorSysDivider;
inline constexpr ui::ColorId kHoverSurface = ui::kColorSysStateHoverOnSubtle;
// Resting and hovered fill of always-visible controls on the sidebar. Both are
// translucent state overlays, so they lighten a dark and darken a light surface
// by a small step and never paint an opaque block; hover is the stronger step.
inline constexpr ui::ColorId kRestingControlSurface = kHoverSurface;
inline constexpr ui::ColorId kRestingControlHoverSurface =
    ui::kColorSysStateRippleNeutralOnSubtle;
inline constexpr ui::ColorId kDropTargetSurface = ui::kColorSysTonalContainer;
inline constexpr ui::ColorId kFocusRing = ui::kColorSysStateFocusRing;
inline constexpr ui::ColorId kDisabledIcon = ui::kColorIconDisabled;
inline constexpr ui::ColorId kModalScrim = ui::kColorSysStateScrim;

// Chromium ThemeService's user color is the one global chrome accent input.
// This default belongs only to persisted workspace/folder identity data and
// must never be used as a component paint replacement for `kAccent` above.
// Design spec 2026-09-29: accent #006B73, #70D6DE on dark surfaces.
inline constexpr SkColor kDefaultAccent = SkColorSetRGB(0x00, 0x6B, 0x73);
inline constexpr SkColor kDefaultAccentDark = SkColorSetRGB(0x70, 0xD6, 0xDE);
// The persisted default stays one value; paint maps it to its dark partner
// so it keeps contrast on dark chrome. Chosen accents paint unchanged.
constexpr SkColor AdaptDefaultAccent(SkColor accent, bool dark_surface) {
  return dark_surface && accent == kDefaultAccent ? kDefaultAccentDark
                                                  : accent;
}
// Persisted workspace/folder accent choices. These are user data values, not
// component paint colors; Views still resolve every chrome state through the
// semantic ColorProvider roles above.
inline constexpr SkColor kUserAccentRed = SkColorSetRGB(0xE4, 0x5E, 0x68);
// The spec's workspace amber and violet.
inline constexpr SkColor kUserAccentOrange = SkColorSetRGB(0xB8, 0x6C, 0x16);
inline constexpr SkColor kUserAccentYellow = SkColorSetRGB(0xE2, 0xB8, 0x4B);
inline constexpr SkColor kUserAccentGreen = SkColorSetRGB(0x54, 0xA9, 0x6B);
inline constexpr SkColor kUserAccentBlue = SkColorSetRGB(0x4F, 0x8D, 0xE8);
inline constexpr SkColor kUserAccentViolet = SkColorSetRGB(0x79, 0x61, 0xB3);

// Shared geometry tokens. Keep dimensions here rather than in individual
// views so later density/theme work can tune the complete native surface as a
// unit. The command bar's content width is derived from its outer width and
// delegate margins; it must not be re-encoded in the view.
inline constexpr int kSidebarWidthDefault = 284;
// The default before 2026-11-08; a stored width equal to it was never chosen
// by the user and therefore moves to the current default.
inline constexpr int kSidebarWidthLegacyDefault = 236;
inline constexpr int kSidebarWidthMinimum = 208;
inline constexpr int kSidebarWidthMaximum = 420;
inline constexpr int kSidebarResizeAreaWidth = 10;
// The trigger remains transparent and is present only while hidden. It is
// deliberately narrower than the native resize affordance so ordinary page
// interaction near the left edge is not captured accidentally.
inline constexpr int kSidebarEdgeRevealHotZoneWidth = 5;
// Compatibility alias for components that use the default layout width.
inline constexpr int kSidebarWidth = kSidebarWidthDefault;
inline constexpr int kSidebarHorizontalInset = 12;
inline constexpr int kSidebarTopInset = 10;
inline constexpr int kSidebarBottomInset = 8;
// Floating/edge-revealed presentation is a card above the page rather than a
// flush dock. Its leading, top and bottom breathing room form one continuous
// outer gutter; the narrower trailing gap keeps the resize affordance close to
// the WebContents without making the card look glued to the window edge.
inline constexpr int kFloatingSidebarOuterInset = 14;
inline constexpr int kFloatingSidebarLeadingInset = kFloatingSidebarOuterInset;
inline constexpr int kFloatingSidebarTrailingInset = 8;
inline constexpr int kFloatingSidebarCornerRadius = 14;
// The floating sidebar casts no shadow; a fine edge in this colour, at this
// opacity, frames its card instead (#112, user decision 22 Nov).
inline constexpr ui::ColorId kFloatingSidebarEdge = kDivider;
inline constexpr int kSidebarPresentationRevealOffset = 18;
// Fixed window-drag/caption area above the sidebar. Floating browser chrome
// must never change this value or shift the complete sidebar surface.
inline constexpr int kSidebarTitlebarHeight = 40;
inline constexpr int kSidebarSectionSpacing = 6;
inline constexpr int kSidebarContentWidth =
    kSidebarWidthDefault - (2 * kSidebarHorizontalInset);
// Saved, temporary, remote and split-tab rows share one density contract.
// Keeping the token sidebar-semantic rather than tree-specific prevents the
// runtime and remote sections from drifting to separate per-view heights.
// Standard has a 40-dip surface and a two-dip gap. Compact stays at 32.
inline constexpr int kSidebarTabRowHeight = 42;
inline constexpr int kSidebarTabCornerRadius = 11;
// Keep even the widest unread count separate from the remote activity dot.
inline constexpr int kSidebarTabStatusInset = 13;
inline constexpr int kTreeIndent = 24;
// Every saved, temporary and split-pane row keeps the same breathing room
// around its active/hover surface. Split segments use the narrower horizontal
// inset so the miniature grid remains readable at sidebar width.
inline constexpr int kSidebarTabRowVerticalInset = 1;
inline constexpr int kSidebarTabRowHorizontalInset = 4;
inline constexpr int kSidebarSplitPaneHorizontalInset = 1;
inline constexpr int kSidebarSplitPaneGap = 2;
// Stacked and grid split segments remain compact, but must still leave enough
// room for a favicon, an elided title and a reliable desktop pointer target.
inline constexpr int kSidebarSplitPaneMinimumHeight = 30;
// Native drag targets use one inset and two deliberately restrained emphasis
// levels. The idle outline makes the complete drop surface discoverable;
// acceptance strengthens it without changing geometry under the pointer.
inline constexpr int kSidebarDropTargetInset = kSidebarTabRowHorizontalInset;
inline constexpr int kSidebarDropTargetOutlineThickness = 1;
inline constexpr int kSidebarDropTargetAcceptingOutlineThickness = 2;
inline constexpr int kSidebarActionCellWidth = 42;
inline constexpr int kSidebarActionCellHeight = 36;
// Header presentation actions are true circles, not narrow 30x36 pills.
inline constexpr int kSidebarHeaderActionSize = 32;
// Header actions sit closer to each other than to the workspace selector,
// which keeps its kSidebarFooterSpacing gap and all remaining width.
inline constexpr int kSidebarHeaderActionSpacing = 4;
inline constexpr int kSidebarFooterSpacing = 8;
// "+ Neuer Tab" row: align with the favicon and title columns.
inline constexpr int kSidebarNewTabRowLeadingInset = 12;
inline constexpr int kSidebarNewTabRowIconGap = 12;
// The saved/temporary boundary is a compact semantic divider, not another tab
// row. Its action and tapered hairline consume these shared dimensions so
// neither the host nor the button can reintroduce stacked vertical padding.
inline constexpr int kSidebarSectionDividerHeight = 24;
inline constexpr int kSidebarSectionDividerSpacing = kSidebarFooterSpacing;
inline constexpr int kSidebarSectionDividerHorizontalInset =
    kSidebarTabRowHorizontalInset;
inline constexpr int kSidebarSectionDividerBottomInset = 2;
inline constexpr int kSidebarSectionDividerActionHorizontalInset = 6;
inline constexpr int kSidebarSectionDividerActionVerticalInset = 2;
inline constexpr int kSidebarSectionDividerActionCornerRadius = 6;
inline constexpr float kSidebarSectionDividerHairlineDarkOpacity = 0.22f;
inline constexpr float kSidebarSectionDividerHairlineLightOpacity = 0.18f;
inline constexpr float kSidebarSectionDividerActionRestingOpacity = 0.72f;
// The "Close all" action's arrow (#114).
inline constexpr int kSidebarSectionActionIconSize = 12;
inline constexpr int kSidebarSectionActionIconSpacing = 4;
// The new-tab/incognito pair sits in one cell but keeps the footer's own gap,
// so the distance inside the pair equals the distance to the neighbouring
// buttons.
inline constexpr int kSidebarSplitActionGap = kSidebarFooterSpacing;
inline constexpr int kSidebarIconSize = 16;
// Native bookmark shelf between the workspace selector and tab surfaces. URL
// bookmarks and folders show short labels and enough width for an
// elided label while the complete row scrolls independently on the x axis.
inline constexpr int kBookmarkShelfHeight = 36;
inline constexpr int kBookmarkShelfVerticalInset = 2;
inline constexpr int kBookmarkShelfItemSize = 32;
inline constexpr int kBookmarkShelfSpacing = 4;
inline constexpr int kBookmarkShelfItemHorizontalInset = 8;
inline constexpr int kBookmarkShelfFolderMinimumWidth = 44;
inline constexpr int kBookmarkShelfFolderMaximumWidth = 112;
inline constexpr float kBookmarkShelfCornerRadius = 8.0f;

// The normal browsing surface leaves enough browser chrome visible at its top
// and sides for the native Glass material to read as a backdrop rather than
// only a sidebar treatment. Its bottom still meets the window edge. These
// insets are real layout, so the renderer receives the viewport it sees.
// Design spec 2026-09-29: a 12 gutter around a 14-radius opaque card.
inline constexpr int kContentCardInset = 12;
inline constexpr int kContentCardCornerRadius = 14;
// views::ViewDecoration takes a Material elevation whose key shadow blurs by
// twice the elevation. These map the glass_tokens elevation shadows (card
// 0 1 2, free panel 0 12 32) onto that scale by blur radius;
// appearance/glass_material.cc static_asserts the correspondence.
inline constexpr int kContentCardShadowElevation = 1;
inline constexpr int kPanelShadowElevation = 16;
// Split panes live inside the same content card and therefore share its
// curvature. The semantic outline roles distinguish inactive, ordinary active
// and security/focus-highlighted panes without hard-coding a light-only
// palette.
inline constexpr int kSplitPaneCornerRadius = kContentCardCornerRadius;
inline constexpr int kSplitPaneInactiveOutlineThickness = 1;
inline constexpr int kSplitPaneActiveOutlineThickness = 2;
inline constexpr int kSplitPaneHighlightedOutlineThickness = 3;
inline constexpr ui::ColorId kSplitPaneInactiveOutline = kDivider;
inline constexpr ui::ColorId kSplitPaneActiveOutline = kAccent;
inline constexpr ui::ColorId kSplitPaneHighlightedOutline = kFocusRing;
// Design spec 2026-09-29: the floating navigation keeps a 12 inset. It
// floats over the content card rather than on its edge: the card's gutter
// plus this inset on both sides and a gap below the card top, so the row
// never looks glued to the window or the card. It stays an overlay; the
// page viewport never changes when it shows or hides.
inline constexpr int kNavigationSurfaceHorizontalInset = 12;
inline constexpr int kNavigationSurfaceTopGap = 12;
inline constexpr int kNavigationSurfaceCornerRadius = 14;
// The row casts no shadow, only its fine edge shows (#112, user decision
// 22 Nov: "Schatten ganz weg"). The edge is one pixel wide and lies on the
// row's outline; the top container keeps that pixel of room below the row
// so nothing cuts the edge off (#107).
inline constexpr int kNavigationSurfaceShadowBottomExtent = 1;
inline constexpr int kNavigationSurfaceRevealOffset = 10;
// Insets of the navigation row within the browser column. The leading card
// inset follows the sidebar presentation (0 while it floats or hides).
constexpr int NavigationSurfaceLeadingInset(int card_leading_inset) {
  return card_leading_inset + kNavigationSurfaceHorizontalInset;
}
inline constexpr int kNavigationSurfaceTrailingInset =
    kContentCardInset + kNavigationSurfaceHorizontalInset;
inline constexpr int kNavigationSurfaceTopInset =
    kContentCardInset + kNavigationSurfaceTopGap;
static_assert(kNavigationSurfaceRevealOffset < kNavigationSurfaceTopGap,
              "the reveal slide starts below the card's top edge");
// The reveal notch paints a 32x4 tab centered at the top of a transparent
// 44x24 hit area, so it stays easy to hit without looking heavy.
inline constexpr int kNavigationRevealNotchWidth = 44;
inline constexpr int kNavigationRevealNotchHeight = 24;
inline constexpr int kNavigationRevealNotchVisualWidth = 32;
inline constexpr int kNavigationRevealNotchVisualHeight = 4;
static_assert(kNavigationRevealNotchVisualWidth <=
                      kNavigationRevealNotchWidth &&
                  kNavigationRevealNotchVisualHeight <=
                      kNavigationRevealNotchHeight,
              "the visible notch lies inside its hit area");

inline constexpr int kCornerRadiusSmall = 8;
inline constexpr int kCornerRadiusMedium = 12;
inline constexpr int kCornerRadiusLarge = 18;
// How far a modal panel rises while it fades in.
inline constexpr float kModalRiseOffset = -6.0f;
inline constexpr int kPanelCornerRadius = kCornerRadiusLarge;
inline constexpr int kControlCornerRadius = kCornerRadiusMedium;
inline constexpr int kRowCornerRadius = kCornerRadiusSmall;
inline constexpr int kControlBorderThickness = 1;

// Keep the panel narrow enough for a side preview. Give the input and
// two-line destinations more breathing room than actions and queries.
inline constexpr int kCommandBarWidth = 600;
inline constexpr int kCommandBarMaximumWidth = 720;
inline constexpr int kCommandBarPanelInset = 10;
inline constexpr int kCommandBarContentWidth =
    kCommandBarWidth - (2 * kCommandBarPanelInset);
inline constexpr int kCommandBarInputHeight = 56;
inline constexpr int kCommandBarInputCornerRadius = 12;
inline constexpr int kCommandBarResultRowHeight = 48;
static_assert(kCommandBarResultRowHeight >= 44 &&
                  kCommandBarResultRowHeight <= 52,
              "command bar website rows are 44-52 high");
inline constexpr int kCommandBarLocalRowHeight = 46;
inline constexpr int kCommandBarVerbatimRowHeight = 40;
inline constexpr int kCommandBarCompactRowHeight = 38;
inline constexpr int kCommandBarResultCornerRadius = 10;
inline constexpr int kCommandBarCornerRadius = 16;
inline constexpr int kCommandBarShadowElevation = 18;
inline constexpr int kCommandBarGroupHeaderFontSize = 11;
inline constexpr int kCommandBarGroupHeaderTopInset = 6;
inline constexpr int kCommandBarLocalGroupHeaderTopInset = 2;
inline constexpr int kCommandBarGroupHeaderBottomInset = 2;
inline constexpr int kCommandBarDividerVerticalMargin = 4;
inline constexpr int kCommandBarDividerHorizontalMargin = 8;
inline constexpr int kCommandBarResultSubtitleFontSize = 12;
inline constexpr int kCommandBarPreviewWidth = 320;
inline constexpr int kCommandBarPreviewThumbnailHeight = 170;
inline constexpr int kCommandBarPreviewInset = 12;
inline constexpr int kCommandBarPreviewSpacing = 10;
inline constexpr int kCommandBarPreviewTextSpacing = 3;
inline constexpr int kCommandBarPreviewGap = 16;
// The card's top sits this far above the selected row's top.
inline constexpr int kCommandBarPreviewRowOffset = 4;
inline constexpr int kCommandBarPreviewCornerRadius = 14;
inline constexpr int kCommandBarPreviewThumbnailCornerRadius = 9;
inline constexpr int kCommandBarPreviewIconSize = 48;
inline constexpr int kCommandBarPreviewIconCornerRadius = 12;
// Shadow 0 25 50, the closest Material elevation to the mockup's 0 20 50.
inline constexpr int kCommandBarPreviewShadowElevation = 25;
inline constexpr int kCommandBarInputFontSize = 19;
inline constexpr int kCommandBarResultTitleFontSize = 15;
inline constexpr int kCommandBarResultOriginFontSize = 12;
inline constexpr int kCommandBarKindLabelFontSize = 11;
inline constexpr int kCommandBarVerticalSpacing = 6;
inline constexpr int kCommandBarResultSpacing = 4;
inline constexpr int kCommandBarResultHorizontalInset = 12;
inline constexpr int kCommandBarResultTextSpacing = 12;
inline constexpr int kCommandBarInputHorizontalInset = 14;
inline constexpr int kCommandBarInputSpacing = 10;
inline constexpr int kCommandBarInputIconSize = 20;
// Vector icons (commands, folders, fallbacks) draw 18 in the 20 box;
// favicons fill the box with 5 corners; engine icons sit at 14 on a disc.
inline constexpr int kCommandBarResultIconSize = 18;
inline constexpr int kCommandBarResultIconBoxSize = 20;
inline constexpr int kCommandBarFaviconCornerRadius = 5;
inline constexpr int kCommandBarEngineIconSize = 14;
// The ↵ keycap of the selected row; a small key, not a row surface.
inline constexpr int kCommandBarAcceptHintWidth = 24;
inline constexpr int kCommandBarAcceptHintHeight = 20;
inline constexpr int kCommandBarKeycapCornerRadius = 5;
inline constexpr int kCommandBarKeycapFontSize = 11;
// Footer: a hairline 2 below the list, then plain hints in 12 pt secondary
// text, 18 apart, inset 8 / 12 / 4.
inline constexpr int kCommandBarFooterDividerMargin = 2;
inline constexpr int kCommandBarFooterTopInset = 8;
inline constexpr int kCommandBarFooterBottomInset = 4;
inline constexpr int kCommandBarFooterGroupSpacing = 18;
inline constexpr int kCommandBarSecondaryTextMaximumWidth = 180;

// Compact, address-bar-anchored developer controls. The surface deliberately
// reuses the same semantic colors, row radius and density as the sidebar so a
// later appearance service can theme both without component-specific code.
inline constexpr int kDeveloperToolkitWidth = 360;
inline constexpr int kDeveloperToolkitInset = 12;
inline constexpr int kDeveloperToolkitRowHeight = 36;
inline constexpr int kDeveloperToolkitControlSpacing = 6;
inline constexpr int kDeveloperToolkitIconSize = 18;
inline constexpr int kDeveloperProfileEditorWidth = 560;
inline constexpr int kDeveloperCookieManagerWidth = 520;
inline constexpr int kDeveloperCookieListMaximumHeight = 280;
inline constexpr int kDeveloperCookieListEditorMaximumHeight = 140;
inline constexpr int kDeveloperCacheStatusWidth = 280;

// Web popup overlays are centered inside the originating WebContents pane.
// Keeping the card, external action rail and motion geometry here ensures the
// popup follows the same density/theme boundary as command bar, sidebar and
// developer surfaces instead of growing a component-local mini design system.
inline constexpr int kPopupCardWidth = 680;
inline constexpr int kPopupCardHeight = 520;
inline constexpr int kPopupCardMinimumWidth = 320;
inline constexpr int kPopupCardMinimumHeight = 220;
inline constexpr int kPopupActionRailWidth = 44;
inline constexpr int kPopupActionRailHeight = 132;
inline constexpr int kPopupActionRailGap = 10;
inline constexpr int kPopupOverlayInset = 24;
inline constexpr int kPopupActionButtonSize = 36;
inline constexpr int kPopupActionIconSize = 18;
inline constexpr int kPopupOriginRowHeight = 36;
inline constexpr int kPopupStatusRowHeight = 32;
inline constexpr int kPopupRevealOffset = 8;
inline constexpr float kPopupScrimOpacity = 0.62f;

// The recent-links hover panel is a compact non-modal surface, not a dialog;
// it keeps its own narrower width and inset.
inline constexpr int kSidebarDialogWidth = 340;

// Modal dialogs (design spec 2026-09-29): Workspace, group and merge dialogs
// are 420 wide, HTTP Auth 480. Every modal shares the panel radius, a 24
// padding, 36-high fields, 32-high buttons and a 20/25 semibold title.
// ahoi/browser/ui/dialog_style applies these to a DialogDelegate.
inline constexpr int kWorkspaceDialogWidth = 420;
inline constexpr int kAuthDialogWidth = 480;
inline constexpr int kDialogPadding = 24;
inline constexpr int kDialogSectionSpacing = 16;
inline constexpr int kDialogLabelSpacing = 8;
inline constexpr int kDialogFieldHeight = 36;
inline constexpr int kDialogButtonHeight = 32;
inline constexpr int kDialogCornerRadius = kCornerRadiusLarge;
inline constexpr int kDialogTitleFontSize = 20;
inline constexpr int kDialogTitleLineHeight = 25;
inline constexpr ui::ColorId kErrorText = ui::kColorSysError;
inline constexpr int kSidebarRecentLinksDialogInset = 10;
inline constexpr int kSidebarSearchTextHorizontalInset = 8;

// Motion is shared by modal panels and the command surface. Keep these
// deliberately short and subtle; accessibility-sensitive reduced-motion
// policy can later map these values to zero at the central token boundary.
inline constexpr base::TimeDelta kTreeMotionDuration = motion::kNormal;
inline constexpr gfx::Tween::Type kMotionEnterCurve = motion::kEaseOut;
inline constexpr gfx::Tween::Type kMotionExitCurve = motion::kEaseIn;
inline constexpr base::TimeDelta kSidebarRevealDuration =
    motion::Resolve(motion::Token::kNormal, motion::Direction::kEnter, false);
inline constexpr base::TimeDelta kSidebarHideDuration =
    motion::Resolve(motion::Token::kNormal, motion::Direction::kExit, false);
inline constexpr base::TimeDelta kWorkspaceTransitionDuration =
    motion::kEmphasized;
inline constexpr base::TimeDelta kSidebarTintTransitionDuration =
    motion::kEmphasized;
inline constexpr int kWorkspaceTransitionOffset = 24;
inline constexpr float kWorkspaceTransitionInitialOpacity = 0.86f;
// Subtle compositor-only micro-crossfade on tab switches: short enough to
// stay snappy without forcing an offscreen render surface, skipping the fade
// altogether during rapid cycling so opacity never trails behind the user.
inline constexpr base::TimeDelta kTabSwitchTransitionDuration =
    base::Milliseconds(90);
inline constexpr base::TimeDelta kTabSwitchRapidCyclingThreshold =
    base::Milliseconds(220);
inline constexpr float kTabSwitchInitialOpacity = 0.88f;
// The drop zones of a split grow into place from here.
inline constexpr float kSplitDropStartScale = 0.98f;
inline constexpr base::TimeDelta kModalFadeInDuration = motion::kQuick;
inline constexpr base::TimeDelta kModalFadeOutDuration =
    motion::Resolve(motion::Token::kQuick, motion::Direction::kExit, false);
inline constexpr base::TimeDelta kPopupRevealDuration = kModalFadeInDuration;
inline constexpr base::TimeDelta kPopupDismissDuration = kModalFadeOutDuration;
inline constexpr base::TimeDelta kPopupFallbackNoticeDuration =
    base::Milliseconds(220);
// The hidden address bar glides in and out with an ease-out over 180 ms
// (user, 22 Nov: "etwa 180–220 ms, Ease-out", #123), so its way out is not
// shortened like other exits; with reduced motion it only cross-fades over the
// same time.
inline constexpr base::TimeDelta kNavigationSurfaceRevealDuration =
    motion::Resolve(motion::Token::kNormal, motion::Direction::kEnter, false);
inline constexpr base::TimeDelta kNavigationSurfaceHideDuration =
    motion::Resolve(motion::Token::kNormal, motion::Direction::kEnter, false);
inline constexpr base::TimeDelta kNavigationSurfaceAutoHideDelay =
    base::Milliseconds(650);
inline constexpr base::TimeDelta kFolderAutoExpandDelay =
    base::Milliseconds(650);
inline constexpr base::TimeDelta kRecentLinksHoverOpenDelay =
    base::Milliseconds(320);
inline constexpr base::TimeDelta kRecentLinksHoverCloseDelay =
    base::Milliseconds(180);
inline constexpr base::TimeDelta kSidebarEdgeRevealHideDelay =
    base::Milliseconds(220);

}  // namespace ahoi::visual_style

#endif  // AHOI_BROWSER_UI_VISUAL_STYLE_H_
