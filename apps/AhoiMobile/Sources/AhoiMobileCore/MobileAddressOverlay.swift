import SwiftUI
import UIKit

/// The iPad (regular width) address editor: a floating card over the page
/// ("Hafen-Karte", docs/design/2026-11-17-ipad-adresseditor). It replaces the
/// UIKit form sheet, whose keyboard-following spring on `UIDropShadowView`
/// sometimes never reported its end, so XCTest waited 60 s before every later
/// step (#51 K1). The app owns the transition and reports its end itself.
struct MobileAddressOverlayHost<Content: View>: View {
    enum Phase: String {
        case hidden, entering, shown, leaving
    }

    @Environment(\.colorScheme) private var colorScheme
    let isPresented: Bool
    let reduceMotion: Bool
    /// Runs once the closing transition has ended (the sheet slot's
    /// `onDismiss` equivalent: a queued successor presents from here).
    let onDismissed: () -> Void
    /// `false` once the card starts entering, `true` once it has gone and
    /// the keyboard with it; the compact sheet waits for it.
    let onHidden: (Bool) -> Void
    /// The card's content; the counter grows on each tap outside the card.
    @ViewBuilder let content: (_ outsideTaps: Int) -> Content

    @State private var shown = false
    @State private var phase: Phase = .hidden
    @State private var outsideTaps = 0
    /// One entering or leaving transition; an interrupted one's completion
    /// never reports for the later one.
    @State private var transition: UInt = 0

    var body: some View {
        ZStack {
            if shown {
                scrim
                    .transition(.opacity)
                card
                    .transition(cardTransition)
            }
#if DEBUG
            // Test marker: UI journeys wait for the app's own completion
            // signal instead of XCTest's animation idle detection.
            // In the top corner: at the screen's centre the element would
            // cover the hit point of whatever lies there for XCUI.
            Color.clear
                .frame(width: 1, height: 1)
                .accessibilityElement(children: .ignore)
                .accessibilityIdentifier("browser.address.overlay.phase")
                .accessibilityValue(phase.rawValue)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                .ignoresSafeArea()
                .allowsHitTesting(false)
#endif
        }
        .onChange(of: isPresented, initial: true) { _, presented in
            presented ? enter() : leave()
        }
    }

    private var scrim: some View {
        Color.black
            .opacity(colorScheme == .dark ? 0.42 : 0.28)
            .ignoresSafeArea()
            .contentShape(Rectangle())
            .onTapGesture { outsideTaps += 1 }
            .accessibilityHidden(true)
    }

    private var card: some View {
        GeometryReader { geometry in
            let windowWidth = geometry.size.width + geometry.safeAreaInsets.leading + geometry.safeAreaInsets.trailing
            let size = MobileAddressOverlayGeometry.cardSize(
                container: geometry.size,
                isSplitView: isSplitView(windowWidth: windowWidth)
            )
            let shape = RoundedRectangle(cornerRadius: MobileAddressOverlayGeometry.cornerRadius, style: .continuous)
            content(outsideTaps)
                .frame(width: size.width, height: size.height)
                .background(shape.fill(Color(uiColor: .secondarySystemGroupedBackground)))
                .clipShape(shape)
                .overlay(shape.strokeBorder(Color.primary.opacity(colorScheme == .dark ? 0.14 : 0.06)))
                .shadow(color: .black.opacity(colorScheme == .dark ? 0.45 : 0.18), radius: 28, y: 12)
                // A container keeps the field's and buttons' own identifiers.
                .accessibilityElement(children: .contain)
                .accessibilityAddTraits(.isModal)
                .accessibilityIdentifier("browser.address.overlay")
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                .padding(.bottom, MobileAddressOverlayGeometry.keyboardGap)
        }
    }

    private var cardTransition: AnyTransition {
        reduceMotion ? .opacity : .opacity.combined(with: .scale(scale: 0.97, anchor: .bottom))
    }

    private func enter() {
        guard !shown else { return }
        phase = .entering
        transition &+= 1
        let current = transition
        onHidden(false)
        withAnimation(animation(entering: true)) {
            shown = true
        } completion: {
            if current == transition { phase = .shown }
        }
    }

    private func leave() {
        guard shown else { return }
        phase = .leaving
        transition &+= 1
        let current = transition
        // The editor ends its own editing when the card closes; the next
        // form sheet presents only once the keyboard has gone, or it would
        // follow the keyboard in the spring that never reported its end
        // (#51 K1).
        withAnimation(animation(entering: false)) {
            shown = false
        } completion: {
            guard current == transition else { return }
            Task { @MainActor in
                await MobileKeyboardDismissal.shared.waitForKeyboardToHide()
                guard current == transition else { return }
                phase = .hidden
                onHidden(true)
                onDismissed()
            }
        }
    }

    private func animation(entering: Bool) -> Animation {
        guard !reduceMotion else {
            return AhoiMotion.contentCrossfade()
        }
        return entering
            ? AhoiMotion.enter()
            : AhoiMotion.exit()
    }

    /// Split View or Slide Over: the window is narrower than its screen.
    /// The scene is the one holding the key window (the card is up while
    /// its field has the keyboard).
    private func isSplitView(windowWidth: CGFloat) -> Bool {
        let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
        guard let scene = scenes.first(where: { $0.keyWindow != nil }) ?? scenes.first else { return false }
        return windowWidth < scene.screen.bounds.width - 1
    }
}

enum MobileAddressOverlayGeometry {
    static let cornerRadius: CGFloat = 26
    static let keyboardGap: CGFloat = 28
    static let cardWidth: CGFloat = 620
    static let splitViewCardWidth: CGFloat = 520
    static let maximumHeight: CGFloat = 560
    static let minimumHeight: CGFloat = 220
    static let sideMargin: CGFloat = 24
    static let topMargin: CGFloat = 24

    /// `container` is the area above the keyboard (SwiftUI keeps the
    /// keyboard safe area), so the card stays anchored above it.
    static func cardSize(container: CGSize, isSplitView: Bool) -> CGSize {
        let preferredWidth = isSplitView ? splitViewCardWidth : cardWidth
        let width = min(preferredWidth, max(container.width - 2 * sideMargin, 0))
        let available = container.height - keyboardGap - topMargin
        // A low window keeps the header and field on screen rather than
        // the minimum height.
        let height = min(maximumHeight, max(available, minimumHeight), max(container.height - keyboardGap, 0))
        return CGSize(width: width, height: height)
    }
}

/// The card's own field surface; the sheet keeps the rounded border.
struct MobileAddressFieldStyle: ViewModifier {
    let isOverlay: Bool

    @ViewBuilder
    func body(content: Content) -> some View {
        if isOverlay {
            content
                .padding(.horizontal, 14)
                .frame(minHeight: 50)
                .background(
                    RoundedRectangle(cornerRadius: 14, style: .continuous)
                        .fill(Color(uiColor: .tertiarySystemFill))
                )
        } else {
            content.textFieldStyle(.roundedBorder)
        }
    }
}

/// On the card the list shows the card's surface and 52 pt rows.
struct MobileAddressOverlayListStyle: ViewModifier {
    let isOverlay: Bool

    @ViewBuilder
    func body(content: Content) -> some View {
        if isOverlay {
            content
                .scrollContentBackground(.hidden)
                .environment(\.defaultMinListRowHeight, 52)
        } else {
            content
        }
    }
}

#if DEBUG
/// `-AhoiUITestColorScheme dark|light`: the color scheme a UI journey
/// documents (the design screenshots of the address card).
enum MobileUITestColorScheme {
    static let launchArgument = "-AhoiUITestColorScheme"

    static var requested: ColorScheme? {
        let arguments = ProcessInfo.processInfo.arguments
        guard let index = arguments.firstIndex(of: launchArgument),
              arguments.indices.contains(index + 1) else { return nil }
        switch arguments[index + 1] {
        case "dark": return .dark
        case "light": return .light
        default: return nil
        }
    }
}
#endif
