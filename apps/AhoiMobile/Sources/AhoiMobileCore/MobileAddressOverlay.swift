import SwiftUI
import UIKit

/// The shared address editor: a floating card over the page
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
    @ViewBuilder let content: (_ outsideTaps: Int, _ expanded: Binding<Bool>) -> Content

    @Environment(\.dynamicTypeSize) private var type
    @State private var expanded = false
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
                isSplitView: isSplitView(windowWidth: windowWidth),
                expanded: expanded, phone: UIDevice.current.userInterfaceIdiom == .phone
            )
            let shape = RoundedRectangle(cornerRadius: MobileAddressOverlayGeometry.cornerRadius, style: .continuous)
            content(outsideTaps, $expanded)
                .frame(width: size.width, height: size.height)
                .background(shape.fill(Color(uiColor: .secondarySystemGroupedBackground)))
                .clipShape(shape)
                .overlay(shape.strokeBorder(Color.primary.opacity(colorScheme == .dark ? 0.14 : 0.06)))
                .shadow(color: .black.opacity(colorScheme == .dark ? 0.45 : 0.18), radius: 28, y: 12)
                // A container keeps the field's and buttons' own identifiers.
                .accessibilityElement(children: .contain)
                .accessibilityAddTraits(.isModal)
                .accessibilityIdentifier("browser.address.overlay")
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .center)
                .animation(reduceMotion ? nil : .smooth(duration: 0.32), value: expanded)
        }
    }

    private var cardTransition: AnyTransition {
        reduceMotion ? .opacity : .opacity.combined(with: .scale(scale: 0.97, anchor: .center))
    }

    private func enter() {
        guard !shown else { return }
        phase = .entering
        transition &+= 1
        let current = transition
        expanded = type.isAccessibilitySize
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
    static let cornerRadius: CGFloat = 22
    static let keyboardGap: CGFloat = 8
    static let cardWidth: CGFloat = 620
    static let splitViewCardWidth: CGFloat = 520
    static let sideMargin: CGFloat = 24

    /// `container` is the area above the keyboard (SwiftUI keeps the
    /// keyboard safe area). Both sizes share the same center.
    static func cardSize(container: CGSize, isSplitView: Bool, expanded: Bool, phone: Bool) -> CGSize {
        let inset: CGFloat = phone ? (expanded || container.width < 390 ? 10 : 18) : sideMargin
        let preferredWidth: CGFloat = phone ? container.width : (expanded ? cardWidth + 80 :
            (isSplitView ? splitViewCardWidth : cardWidth))
        let available = max(0, container.height - 2 * keyboardGap)
        let target: CGFloat = expanded ? (phone ? available : 740) : (phone ? 295 : 360)
        let height = min(available, target)
        return CGSize(width: min(preferredWidth, max(container.width - 2 * inset, 0)), height: height)
    }
}

struct MobileAddressFieldStyle: ViewModifier {
    let focused: Bool

    func body(content: Content) -> some View {
        content
            .padding(.horizontal, 15)
            .frame(minHeight: 52)
            .background(
                Capsule(style: .continuous)
                    .fill(MobileBrowserChromeTheme.mist)
            )
            .overlay {
                Capsule(style: .continuous)
                    .strokeBorder(MobileBrowserChromeTheme.lagoon.opacity(focused ? 0.85 : 0.25), lineWidth: focused ? 2 : 1)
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

enum MobileCommandScope: String, CaseIterable {
    case all, tabs, library, actions

    var title: String {
        switch self {
        case .all: CompanionL10n.string("browser.command.all", fallback: "All")
        case .tabs: CompanionL10n.string("browser.tabs.title", fallback: "Tabs")
        case .library: CompanionL10n.string("browser.command.library", fallback: "Library")
        case .actions: CompanionL10n.string("browser.search.actions", fallback: "Actions")
        }
    }
}

/// One ordered list for both touch and keyboard. Stable identifiers prevent a
/// late library hit from replacing an explicitly highlighted result.
struct MobileCommandItem: Identifiable {
    let id: String
    let scope: MobileCommandScope
    let title: String
    let detail: String
    let icon: String
    let action: () -> Void

    init(_ id: String, _ scope: MobileCommandScope, _ title: String, _ icon: String,
         _ detail: String = "", action: @escaping () -> Void) {
        self.id = id
        self.scope = scope
        self.title = title
        self.detail = detail
        self.icon = icon
        self.action = action
    }
}

struct MobileAddressCommandResults: View {
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceOverride
    @Environment(\.dynamicTypeSize) private var type
    @Binding var scope: MobileCommandScope
    @Binding var selection: String?
    let items: [MobileCommandItem]
    let query: String
    let allowsLibrary: Bool
    let expanded: Bool
    let onInput: (String) -> Void
    @State private var scrolled = false

    var body: some View {
        VStack(spacing: 2) {
            HStack(spacing: 0) {
                ScrollView(.horizontal) {
                    HStack(spacing: 6) {
                        ForEach(MobileCommandScope.allCases, id: \.self) { filter in
                            if allowsLibrary || filter != .library {
                                Button {
                                    selection = nil
                                    scope = filter
                                } label: {
                                    Text(filter.title)
                                        .font(.subheadline.weight(.semibold))
                                        .padding(.horizontal, expanded ? 9 : 13).padding(.vertical, 8)
                                        .foregroundStyle(scope == filter ? Color.white : Color.primary)
                                        .background(scope == filter ? MobileBrowserChromeTheme.activeTab :
                                            Color.primary.opacity(0.06), in: Capsule())
                                        .frame(minHeight: 44).contentShape(Rectangle())
                                }
                                .buttonStyle(.plain)
                                .accessibilityAddTraits(scope == filter ? .isSelected : [])
                                .accessibilityIdentifier("browser.command.filter." + filter.rawValue)
                            }
                        }
                    }
                    .animation((reduceOverride ?? reduceMotion) ? nil : AhoiMotion.press(), value: scope)
                }
                .scrollIndicators(.hidden)
                if expanded { MobileAddressCommandInputTools(onInput: onInput) }
            }
            ScrollViewReader { reader in
                List {
                    ForEach(MobileCommandScope.allCases, id: \.self) { group in
                        let rows = items.filter { $0.scope == group }
                        if !rows.isEmpty {
                            Section {
                                ForEach(rows) { item in
                                    commandRow(item)
                                        .id(item.id)
                                        .listRowInsets(EdgeInsets(top: 2, leading: 0, bottom: 2, trailing: 0))
                                        .listRowBackground(Color.clear)
                                        .listRowSeparator(.hidden)
                                }
                            } header: {
                                if expanded && group != .all && scope == .all {
                                    Text(group == .tabs
                                        ? CompanionL10n.string("browser.search.open_tabs", fallback: "Open tabs")
                                        : group.title)
                                        .font(.subheadline.weight(.semibold))
                                        .listRowInsets(EdgeInsets())
                                }
                            }
                        }
                    }
                }
                .listStyle(.plain)
                .listSectionSpacing(expanded ? .compact : .custom(2))
                .scrollContentBackground(.hidden)
                .environment(\.defaultMinListRowHeight, 48)
                .overlay {
                    if items.isEmpty { ContentUnavailableView.search(text: query) }
                }
                .onScrollGeometryChange(for: Bool.self) { geometry in
                    geometry.contentOffset.y + geometry.contentInsets.top > 1
                } action: { _, belowTop in scrolled = belowTop }
                .onChange(of: selection) { _, id in
                    if let id { reader.scrollTo(id) }
                }
                .onChange(of: query) { _, _ in
                    if scrolled, let first = items.first { reader.scrollTo(first.id, anchor: .top) }
                }
                .onChange(of: items.first?.id) { _, first in
                    if scrolled, selection == nil, let first { reader.scrollTo(first, anchor: .top) }
                }
            }
        }
    }

    private func commandRow(_ item: MobileCommandItem) -> some View {
        let focused = selection == item.id || (selection == nil && item.id == "browser.search.navigate")
        // Keep the destination visible even before a tab or saved result is
        // selected. A page title alone does not identify its source.
        let destination = item.scope == .tabs || item.scope == .library
        let detail = destination && !expanded
            ? (URL(string: item.detail)?.host ?? item.detail) : item.detail
        return Button(action: item.action) {
            HStack(spacing: 12) {
                Image(systemName: item.icon)
                    .foregroundStyle(MobileBrowserChromeTheme.lagoon)
                    .frame(width: 30, height: 34)
                    .accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 2) {
                    Text(item.title).font(.body.weight(.medium)).lineLimit(type.isAccessibilitySize ? nil : 1)
                    if !detail.isEmpty && (destination || expanded || focused || type.isAccessibilitySize) {
                        Text(detail).font(.caption).foregroundStyle(.secondary)
                            .lineLimit(type.isAccessibilitySize ? 3 : 1).truncationMode(.middle)
                    }
                }
                Spacer(minLength: 0)
                Image(systemName: focused ? "return" : "arrow.up.right")
                    .font(.subheadline.weight(.medium))
                    .foregroundStyle(focused ? MobileBrowserChromeTheme.lagoon : Color.secondary)
                    .accessibilityHidden(true)
            }
            .multilineTextAlignment(.leading)
            .padding(.horizontal, 10).padding(.vertical, 6)
            .frame(maxWidth: .infinity, minHeight: 48, alignment: .leading)
            .background(focused ? MobileBrowserChromeTheme.lagoon.opacity(0.12) : .clear,
                        in: RoundedRectangle(cornerRadius: 14))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .keyboardShortcut(selection == item.id ? .defaultAction : nil)
        .accessibilityIdentifier(item.id)
        .accessibilityAddTraits(focused ? .isSelected : [])
    }
}
