import SwiftUI

/// The introduction on the first launch of a new installation (#66).
public enum MobileFirstRun {
    public static let presentedKey = "AhoiMobile.FirstRun.Presented"
    /// A new installation whose introduction has not appeared yet. A later
    /// launch finds stored data, but it is still the same new installation.
    static let pendingKey = "AhoiMobile.FirstRun.Pending"
    /// Launches that must reach the browser at once, such as UI tests.
    public static let skipArgument = "-AhoiSkipFirstRun"

    /// Decides at the start of a launch, before the launch stores anything,
    /// whether it offers the introduction. Only a new installation does. An
    /// installation that already holds data (an update) is marked at once and
    /// never sees it. A new one is marked only by `markPresented`, so a launch
    /// that fails before the introduction appears offers it again.
    public static func claim(
        defaults: UserDefaults,
        hasExistingData: Bool,
        arguments: [String] = ProcessInfo.processInfo.arguments
    ) -> Bool {
        guard !defaults.bool(forKey: presentedKey) else { return false }
        let pending = defaults.bool(forKey: pendingKey)
        var skipped = (hasExistingData && !pending) || arguments.contains(skipArgument)
#if DEBUG
        skipped = skipped || arguments.contains {
            $0.hasPrefix("-AhoiUITest") || $0.hasPrefix("-AhoiPerformance")
        }
#endif
        if skipped {
            defaults.set(true, forKey: presentedKey)
            defaults.removeObject(forKey: pendingKey)
        } else {
            defaults.set(true, forKey: pendingKey)
        }
        return !skipped
    }

    /// Marks the introduction as shown when it appears, never later: it does
    /// not come back, not after a launch that ended during it and not in a
    /// scene that iOS builds anew. False when it was shown already.
    public static func markPresented(defaults: UserDefaults) -> Bool {
        guard !defaults.bool(forKey: presentedKey) else { return false }
        defaults.set(true, forKey: presentedKey)
        defaults.removeObject(forKey: pendingKey)
        return true
    }
}

/// Three steps, each one skippable: what Ahoi is, the search engine, sync.
struct MobileFirstRunView: View {
    enum Step: Int, CaseIterable {
        case welcome
        case search
        case sync
    }

    @ObservedObject var model: CompanionAppModel
    let accentTint: Color
    let onSetUpSync: @MainActor () -> Void
    let onFinish: @MainActor () -> Void
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var step: Step = .welcome
    @State private var searchEngine: MobileSearchEngine
    @AccessibilityFocusState private var titleFocused: Bool

    init(
        model: CompanionAppModel,
        searchEngine: MobileSearchEngine,
        accentTint: Color,
        onSetUpSync: @escaping @MainActor () -> Void,
        onFinish: @escaping @MainActor () -> Void
    ) {
        self.model = model
        self.accentTint = accentTint
        self.onSetUpSync = onSetUpSync
        self.onFinish = onFinish
        _searchEngine = State(initialValue: searchEngine)
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    Text(CompanionL10n.format(
                        "firstrun.step", fallback: "Step %1$d of %2$d",
                        step.rawValue + 1, Step.allCases.count
                    ))
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                    if step == .welcome {
                        AhoiVoyageIllustration(accentTint: accentTint, drifts: false,
                                               reduceMotion: reduceMotion, colorScheme: colorScheme)
                            .frame(height: 154).accessibilityHidden(true)
                    } else {
                        Image(systemName: symbol)
                            .font(.system(size: 44, weight: .regular))
                            .foregroundStyle(accentTint)
                            .accessibilityHidden(true)
                    }
                    Text(title)
                        .font(.largeTitle.bold())
                        .accessibilityAddTraits(.isHeader)
                        .accessibilityFocused($titleFocused)
                    Text(message)
                        .font(.body)
                        .foregroundStyle(.secondary)
                    if step == .welcome {
                        NavigationLink { MobileBrowserGuide() } label: {
                            Label(CompanionL10n.string("guide.discover", fallback: "Explore Ahoi"), systemImage: "book")
                                .frame(maxWidth: .infinity, minHeight: 44)
                        }
                        .buttonStyle(.bordered)
                        .accessibilityIdentifier("firstrun.guide")
                    }
                    if step == .search { searchChoices }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(24)
            }
            .safeAreaInset(edge: .bottom) { actions }
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button(CompanionL10n.string("firstrun.skip", fallback: "Skip"), action: onFinish)
                        .accessibilityIdentifier("firstrun.skip")
                }
            }
        }
        .tint(accentTint)
        .onChange(of: step) { _, _ in titleFocused = true }
    }

    private var searchChoices: some View {
        VStack(spacing: 0) {
            ForEach(MobileSearchEngine.allCases) { engine in
                Button {
                    searchEngine = engine
                    model.setBrowserSearchEngine(engine)
                } label: {
                    HStack {
                        Text(engine.localizedName)
                        Spacer()
                        if engine == searchEngine {
                            Image(systemName: "checkmark").foregroundStyle(accentTint)
                        }
                    }
                    .padding(.vertical, 12)
                    .padding(.horizontal, 16)
                    .frame(minHeight: 44)
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityAddTraits(engine == searchEngine ? .isSelected : [])
                .accessibilityIdentifier("firstrun.search.\(engine.rawValue)")
                if engine != MobileSearchEngine.allCases.last { Divider().padding(.leading, 16) }
            }
        }
        .background(.fill.quaternary, in: RoundedRectangle(cornerRadius: 12))
    }

    private var actions: some View {
        VStack(spacing: 8) {
            if step == .sync && syncAvailable {
                Button(action: onSetUpSync) {
                    Text(CompanionL10n.string("firstrun.sync.set_up", fallback: "Set Up in Settings"))
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier("firstrun.sync.set-up")
                Button(CompanionL10n.string("firstrun.later", fallback: "Later"), action: onFinish)
                    .accessibilityIdentifier("firstrun.done")
            } else {
                Button {
                    if let next = Step(rawValue: step.rawValue + 1) { step = next } else { onFinish() }
                } label: {
                    Text(step == .sync
                         ? CompanionL10n.string("firstrun.done", fallback: "Start Browsing")
                         : CompanionL10n.string("firstrun.next", fallback: "Continue"))
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier(step == .sync ? "firstrun.done" : "firstrun.next")
            }
        }
        .controlSize(.large)
        .padding(.horizontal, 24)
        .padding(.vertical, 12)
        .background(.bar)
    }

    /// This build carries a CloudKit configuration; sync itself starts only
    /// when it is switched on in Settings.
    private var syncAvailable: Bool { model.syncRuntimeFactory != nil }

    private var symbol: String {
        switch step {
        case .welcome: "sailboat"
        case .search: "magnifyingglass"
        case .sync: syncAvailable ? "laptopcomputer.and.iphone" : "iphone"
        }
    }

    private var title: String {
        switch step {
        case .welcome:
            CompanionL10n.string("firstrun.welcome.title", fallback: "Welcome to AhoiBrowser")
        case .search:
            CompanionL10n.string("firstrun.search.title", fallback: "Your Search Engine")
        case .sync:
            CompanionL10n.string("firstrun.sync.title", fallback: "Ahoi on Your Mac")
        }
    }

    private var message: String {
        switch step {
        case .welcome:
            CompanionL10n.string(
                "firstrun.welcome.message",
                fallback: "Your workspaces, folders and tabs are in the sidebar. Tap the tab count to switch to private tabs."
            )
        case .search:
            CompanionL10n.string(
                "firstrun.search.message",
                fallback: "When what you type in the address bar is not an address, AhoiBrowser searches for it here. Your choice applies right away; you can change it in Settings."
            )
        case .sync:
            syncAvailable
                ? CompanionL10n.string(
                    "firstrun.sync.message",
                    fallback: "AhoiBrowser can keep workspaces, bookmarks and tabs in step with Ahoi on your Mac, encrypted, through your iCloud account. Sync stays off until you switch it on in Settings. Without it, everything stays on this device."
                )
                : CompanionL10n.string(
                    "firstrun.sync.unavailable",
                    fallback: "This build of AhoiBrowser does not sync. Everything stays on this device."
                )
        }
    }
}
