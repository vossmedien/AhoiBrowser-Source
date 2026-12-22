import SwiftUI
import UIKit
import AhoiCloudKitSpike

struct MobileHarborDeckView: View {
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceMotionOverride
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.colorSchemeContrast) private var colorSchemeContrast
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @ScaledMetric(relativeTo: .subheadline) private var workspaceSize: CGFloat = 44
    let inToolbar: Bool
    let narrowToolbar: Bool
    let mode: MobileBrowsingMode
    let isCollapsed: Bool
    let workspaceName: String?
    let workspaceSystemImage: String
    let accentTint: Color
    let addressLabel: String
    let addressAccessibilityValue: String
    let securitySystemImage: String
    let visibleTabCount: Int
    let canGoBack: Bool
    let canGoForward: Bool
    let isLoading: Bool
    /// A new tab has nothing to load again; its pill is the search field.
    let hasPage: Bool
    let canSwitchWorkspace: Bool
    let workspaces: [Workspace]
    let selectedWorkspaceID: WorkspaceID?
    let onGoBack: () -> Void
    let onGoForward: () -> Void
    let onPresentAddress: () -> Void
    let onReloadOrStop: () -> Void
    let onPresentTabs: () -> Void
    let onPresentMore: () -> Void
    /// On an empty phone surface, this replaces a disabled Back button with
    /// a real primary action without adding a fifth cramped control.
    var onCreateTab: (() -> Void)? = nil
    let onSwitchWorkspace: (Int) -> Void
    let onSelectWorkspace: (WorkspaceID) -> Void
    /// Flick through recently used tabs (ADR 0012, MOB-FLICK); false if none.
    let onSwitchRecentTab: (Int) -> Bool
    /// The tab a flick in a direction would reach, for the drag preview.
    var recentTabPreview: (Int) -> MobileTabRecord? = { _ in nil }
    /// A normal tab's in-memory WebKit picture. The browser owns the cache;
    /// this surface never asks WebKit to render while a finger is dragging.
    var recentTabThumbnail: (MobileTabRecord) -> UIImage? = { _ in nil }
    /// A brief, non-private task card above the dock (download, reader, or
    /// media). It is intentionally supplied by the browser root so this view
    /// cannot observe private runtime state.
    var nearbyTabs: () -> [MobileTabRecord] = { [] }
    var chooseNearbyTab: (UUID) -> Void = { _ in }
    var activity: MobileHarborDeckActivity? = nil
    /// Opens or controls the activity without exposing a runtime owner here.
    var onActivateActivity: (MobileHarborDeckActivity) -> Void = { _ in }
    @State private var flickPreview: MobileRecentTabFlickState?
    private var reduceMotion: Bool { reduceMotionOverride ?? systemReduceMotion }
    var body: some View {
        if inToolbar {
            HStack(spacing: 6) {
                addressPill
                    .help(CompanionL10n.string("browser.ipad.toolbar.address", fallback: "Open address and search") + " (⌘L)")
                reloadButton
                    .help(CompanionL10n.string(
                        isLoading ? "browser.stop" : "browser.reload",
                        fallback: isLoading ? "Stop loading" : "Reload"
                    ) + (isLoading ? "" : " (⌘R)"))
            }
            .buttonStyle(.plain)
            .frame(minWidth: 180, idealWidth: 360, maxWidth: 620)
        } else {
            floatingDeck
        }
    }

    private var floatingDeck: some View {
        deckContent
        .font(.body.weight(.semibold))
        .padding(.horizontal, isCollapsed ? 6 : 8)
        .padding(.vertical, isCollapsed ? 4 : 6)
        .background(cardBackground, in: RoundedRectangle(
            cornerRadius: deckCornerRadius,
            style: .continuous
        ))
        .overlay {
            RoundedRectangle(cornerRadius: deckCornerRadius, style: .continuous)
                .stroke(accentTint.opacity(chromeStrokeOpacity), lineWidth: 1)
                .allowsHitTesting(false)
        }
        .shadow(
            color: Color.black.opacity(isCollapsed ? 0.09 : 0.13),
            radius: isCollapsed ? 8 : 16,
            y: isCollapsed ? 3 : 7
        )
        .padding(.horizontal, isCollapsed ? 6 : 8)
        // Move the 2 pt lost inside each edge outside. WebKit keeps its viewport.
        .padding(.vertical, isCollapsed ? 9 : 7)
        .background(mode == .privateBrowsing
                    ? MobileBrowserChromeTheme.privateBackground
                    : Color(uiColor: .systemBackground))
        .buttonStyle(MobileChromeButtonStyle())
        .overlay(alignment: .top) { aboveDeckCard.frame(height: 0, alignment: .bottom) }
        .environment(\.colorScheme, mode == .privateBrowsing ? .dark : colorScheme)
    }
    @ViewBuilder private var aboveDeckCard: some View {
        if let flickPreview {
            MobileRecentTabFlickPreview(
                tab: flickPreview.tab, direction: flickPreview.direction,
                willCommit: flickPreview.willCommit,
                thresholdProgress: flickPreview.thresholdProgress,
                accentTint: accentTint,
                thumbnail: flickPreview.tab.mode == .normal
                    ? recentTabThumbnail(flickPreview.tab)
                    : nil
            )
            .fixedSize(horizontal: false, vertical: true)
            .padding(.horizontal, inToolbar ? 0 : 28)
            .offset(x: reduceMotion ? 0 : max(-24, min(24, flickPreview.offset)), y: inToolbar ? 58 : -4)
            .allowsHitTesting(false)
            .transition(flickPreviewTransition)
        } else if let activity, mode == .normal {
            MobileHarborDeckActivityView(
                activity: activity, accentTint: accentTint,
                onActivate: onActivateActivity
            )
                .padding(.horizontal, 20)
                .offset(y: inToolbar ? 58 : -4)
                .transition(flickPreviewTransition)
        }
    }

    private var deckContent: some View {
        MobileHarborControlsLayout(
            usesAccessibilityLayout: dynamicTypeSize.isAccessibilitySize
        ) {
            MobileTabCountButton(count: visibleTabCount, onPresentTabs: onPresentTabs, opensSidebar: true)
                .modifier(MobileSidebarScrubber(candidates: nearbyTabs, select: chooseNearbyTab, tint: accentTint))
                .zIndex(1)
            navigationButton
            addressPill
            moreButton
        }
        .fixedSize(horizontal: false, vertical: true)
    }
    private var backButton: some View {
        Button(action: onGoBack) {
            chromeIcon("chevron.backward")
        }
        .disabled(!canGoBack)
        .hoverEffect(.highlight)
        .accessibilityIdentifier("browser.back")
        .accessibilityLabel(CompanionL10n.string("browser.back", fallback: "Back"))
        // The deck is one row (board V01): Forward lives in the page menu and
        // here, on a long press.
        .contextMenu {
            if canGoForward {
                Button(action: onGoForward) {
                    Label(
                        CompanionL10n.string("browser.forward", fallback: "Forward"),
                        systemImage: "chevron.forward"
                    )
                }
                .accessibilityIdentifier("browser.back.forward")
            }
        }
    }

    @ViewBuilder
    private var navigationButton: some View {
        if !inToolbar, !hasPage, !canGoBack, let onCreateTab {
            Button(action: onCreateTab) {
                chromeIcon("plus")
            }
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.harbor-deck.new-tab")
            .accessibilityLabel(CompanionL10n.string(
                mode == .privateBrowsing ? "browser.new_private_tab" : "browser.new_tab",
                fallback: mode == .privateBrowsing ? "New Private Tab" : "New Tab"
            ))
        } else {
            backButton
        }
    }

    // Workspace and address must be separate hit targets, including for VoiceOver.
    private var addressPill: some View {
        HStack(spacing: 0) {
            if inToolbar, !isCollapsed, !narrowToolbar || canSwitchWorkspace { workspaceMenu }
            addressButton
            if !isCollapsed, !inToolbar, hasPage {
                reloadButton
                    .transition(chromeVisibilityTransition)
            }
        }
        .background {
            if inToolbar {
                Capsule().fill(addressBackground)
            }
        }
        .overlay {
            if inToolbar {
                Capsule()
                    .stroke(accentTint.opacity(addressStrokeOpacity), lineWidth: 1)
                    .allowsHitTesting(false)
            }
        }
        .overlay(alignment: .topTrailing) {
            if isLoading {
                Capsule()
                    .fill(addressIconTint)
                    .frame(width: 22, height: 2)
                    .padding(.top, inToolbar ? 4 : 1)
                    .padding(.trailing, 14)
                    .accessibilityHidden(true)
            }
        }
    }

    private var addressButton: some View {
        Button(action: onPresentAddress) {
            HStack(spacing: 8) {
                Image(systemName: securitySystemImage)
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(addressIconTint)
                    .contentTransition(symbolContentTransition)
                    .animation(contentAnimation, value: securitySystemImage)
                    .accessibilityHidden(true)
                Text(dynamicTypeSize.isAccessibilitySize && !hasPage && mode == .normal
                     ? CompanionL10n.string("search.title", fallback: "Search")
                     : (isCollapsed ? compactAddressLabel : addressLabel))
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .minimumScaleFactor(0.85)
                    .font(.subheadline.weight(.semibold))
                    .contentTransition(.opacity)
                    .animation(contentAnimation, value: addressLabel)
                Spacer(minLength: 0)
            }
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
            .padding(.horizontal, inToolbar ? 12 : 8)
            .contentShape(Rectangle())
        }
        .hoverEffect(.highlight)
        .accessibilityIdentifier(mode == .privateBrowsing
                                 ? "browser.address.private"
                                 : "browser.address")
        .accessibilityLabel(CompanionL10n.string(
            mode == .privateBrowsing
                ? "browser.private.address.accessibility"
                : "browser.address.accessibility",
            fallback: mode == .privateBrowsing
                ? "Private address and search"
                : "Address and search"
        ))
        .accessibilityValue(Text(addressAccessibilityValue))
        // Keep WebKit's back/forward edge swipe on the web view.
        // High priority: once the finger has moved 28 pt the drag owns the
        // touch, so lifting it inside the control is not also a tap that
        // opens the address editor. A shorter touch stays a tap.
        .highPriorityGesture(
            DragGesture(minimumDistance: 28)
                .onChanged(updateFlickPreview)
                .onEnded { value in
                    dismissFlickPreview()
                    guard let direction = MobileRecentTabFlickState.direction(
                        of: value.translation, committing: true
                    ) else { return }
                    // Rightward reveals the previously used tab, as in Safari.
                    flickRecentTab(direction)
                }
        )
        .overlay(alignment: .top) {
            if inToolbar { aboveDeckCard }
        }
        .accessibilityAction(named: Text(CompanionL10n.string(
            "browser.tabs.previous", fallback: "Previous Tab"
        ))) { flickRecentTab(1) }
        .accessibilityAction(named: Text(CompanionL10n.string(
            "browser.tabs.next", fallback: "Next Tab"
        ))) { flickRecentTab(-1) }
    }

    private var workspaceMenu: some View {
        Menu {
            if canSwitchWorkspace {
                ForEach(workspaces) { workspace in
                    Button { onSelectWorkspace(workspace.id) } label: {
                        Label(
                            workspace.name,
                            systemImage: workspace.id == selectedWorkspaceID
                                ? "checkmark"
                                : MobileWorkspaceIconPolicy.systemName(for: workspace)
                        )
                    }
                    .accessibilityIdentifier(
                        "browser.workspace.select.\(workspace.id.rawValue.uuidString.lowercased())"
                    )
                }
                Divider()
                Button(CompanionL10n.string(
                    "browser.workspace.previous",
                    fallback: "Previous workspace"
                )) {
                    onSwitchWorkspace(-1)
                }
                .accessibilityIdentifier("browser.workspace.previous")
                Button(CompanionL10n.string(
                    "browser.workspace.next",
                    fallback: "Next workspace"
                )) {
                    onSwitchWorkspace(1)
                }
                .accessibilityIdentifier("browser.workspace.next")
            }
        } label: {
            Image(systemName: workspaceSymbol)
                .font(.caption2.weight(.bold))
                .foregroundStyle(mode == .normal
                    ? MobileBrowserChromeTheme.brandMoment
                    : MobileBrowserChromeTheme.privateAccent)
                .frame(width: 28, height: 28)
                .background(accentTint.opacity(0.16), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                .frame(width: 44, height: min(52, max(44, workspaceSize)))
                .contentShape(Rectangle())
        }
        .hoverEffect(.highlight)
        .disabled(!canSwitchWorkspace)
        .accessibilityIdentifier("browser.harbor-deck.workspace")
        .accessibilityLabel(CompanionL10n.format(
            "browser.workspace.switch_named",
            fallback: "Workspace %@",
            deckTitle
        ))
    }

    private func flickRecentTab(_ direction: Int) {
        // The browser root gives the haptic tap for every tab switch.
        guard visibleTabCount > 1 else { return }
        _ = onSwitchRecentTab(direction)
    }

    private func updateFlickPreview(_ value: DragGesture.Value) {
        guard visibleTabCount > 1,
              let direction = MobileRecentTabFlickState.direction(
                of: value.translation, committing: false
              ) else {
            dismissFlickPreview()
            return
        }
        let tab = flickPreview?.direction == direction
            ? flickPreview?.tab
            : recentTabPreview(direction)
        guard let tab else {
            dismissFlickPreview()
            return
        }
        flickPreview = MobileRecentTabFlickState(
            tab: tab, direction: direction, translation: value.translation
        )
    }

    private func dismissFlickPreview() {
        guard flickPreview != nil else { return }
        withAnimation(flickPreviewAnimation) {
            flickPreview = nil
        }
    }

    private var reloadButton: some View {
        Button(action: onReloadOrStop) {
            chromeIcon(isLoading ? "xmark" : "arrow.clockwise")
                .contentTransition(symbolContentTransition)
                .animation(contentAnimation, value: isLoading)
        }
        .hoverEffect(.highlight)
        .accessibilityIdentifier("browser.reload-stop")
        .accessibilityLabel(CompanionL10n.string(
            isLoading ? "browser.stop" : "browser.reload",
            fallback: isLoading ? "Stop loading" : "Reload"
        ))
    }

    private var moreButton: some View {
        Button(action: onPresentMore) {
            chromeIcon("ellipsis.circle")
        }
        .hoverEffect(.highlight)
        .accessibilityIdentifier("browser.more")
        .accessibilityLabel(CompanionL10n.string(
            "browser.more.accessibility",
            fallback: "More browser actions"
        ))
    }

    private func chromeIcon(_ systemName: String) -> some View {
        Image(systemName: systemName)
            .frame(width: 44, height: 44)
            .contentShape(Rectangle())
    }

    private var deckTitle: String {
        if mode == .privateBrowsing {
            return CompanionL10n.string("browser.private", fallback: "Private")
        }
        return workspaceName ?? CompanionL10n.string(
            "browser.tabs.title",
            fallback: "Tabs"
        )
    }

    private var compactAddressLabel: String {
        hasPage ? addressLabel : "\(deckTitle) · \(addressLabel)"
    }

    private var workspaceSymbol: String {
        mode == .privateBrowsing ? "hand.raised.fill" : workspaceSystemImage
    }

    private var contentAnimation: Animation {
        MobileBrowserChromeTheme.chromeContentAnimation(
            toCollapsed: isCollapsed,
            reduceMotion: reduceMotion
        )
    }

    private var chromeVisibilityTransition: AnyTransition {
        if reduceMotion {
            return .opacity.animation(contentAnimation)
        }
        return .opacity.combined(with: .offset(y: 8))
    }

    private var flickPreviewTransition: AnyTransition {
        guard !reduceMotion else { return .opacity }
        return .opacity.combined(with: .scale(scale: 0.96, anchor: .bottom))
    }

    private var flickPreviewAnimation: Animation? {
        guard !reduceMotion else { return nil }
        return .interactiveSpring(response: 0.24, dampingFraction: 0.88, blendDuration: 0.1)
    }

    private var symbolContentTransition: ContentTransition {
        reduceMotion ? .opacity : .symbolEffect(.replace)
    }

    private var cardBackground: AnyShapeStyle {
        if reduceTransparency {
            return AnyShapeStyle(Color(uiColor: .secondarySystemBackground))
        }
        return AnyShapeStyle(.regularMaterial)
    }

    private var addressBackground: AnyShapeStyle {
        if reduceTransparency {
            return AnyShapeStyle(Color(uiColor: .tertiarySystemBackground))
        }
        return AnyShapeStyle(.ultraThinMaterial)
    }

    private var chromeStrokeOpacity: Double {
        colorSchemeContrast == .increased ? 0.42 : 0.20
    }

    private var addressStrokeOpacity: Double {
        colorSchemeContrast == .increased ? 0.36 : 0.18
    }

    private var deckCornerRadius: CGFloat { isCollapsed ? 18 : 24 }

    private var addressIconTint: Color {
        mode == .privateBrowsing
            ? MobileBrowserChromeTheme.privateAccent
            : accentTint
    }
}

struct MobileTabCountButton: View {
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceMotionOverride
    let count: Int
    let onPresentTabs: () -> Void

    var opensSidebar = false

    private var reduceMotion: Bool { reduceMotionOverride ?? systemReduceMotion }

    var body: some View {
        Button(action: onPresentTabs) {
            ZStack {
                if opensSidebar {
                    Image(systemName: "sidebar.left").font(.body.weight(.medium))
                        .overlay(alignment: .topTrailing) {
                            countText.font(.system(size: 10, weight: .bold, design: .rounded))
                                .foregroundStyle(Color(uiColor: .systemBackground))
                                .padding(.horizontal, 4).frame(minWidth: 16, minHeight: 16)
                                .background(MobileBrowserChromeTheme.lagoon, in: Capsule())
                                .offset(x: 8, y: -7)
                        }
                } else {
                    countText.font(.system(size: 12, weight: .bold, design: .rounded))
                        .frame(minWidth: 20, minHeight: 20)
                        .padding(.horizontal, 2)
                        .overlay { RoundedRectangle(cornerRadius: 6).strokeBorder(lineWidth: 1.7) }
                }
            }
            .frame(width: 44, height: 44)
            .contentShape(Rectangle())
        }
        .hoverEffect(.highlight)
        .accessibilityIdentifier("browser.tabs")
        .accessibilityLabel(
            count == 1
                ? CompanionL10n.string("browser.tabs.count.one", fallback: "1 tab")
                : CompanionL10n.format(
                    "browser.tabs.count",
                    fallback: "%d tabs",
                    count
                )
        )
        .accessibilityValue(Text(String(count)))
    }

    private var countText: some View {
        Text(count > 99 ? "99+" : String(count))
            .monospacedDigit()
            .contentTransition(tabCountContentTransition)
            .animation(MobileBrowserChromeTheme.chromeContentAnimation(
                toCollapsed: false, reduceMotion: reduceMotion
            ), value: count)
    }

    private var tabCountContentTransition: ContentTransition {
        reduceMotion
            ? .opacity
            : .numericText(value: Double(count))
    }
}
