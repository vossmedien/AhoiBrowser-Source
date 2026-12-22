import SwiftUI
import AhoiCloudKitSpike

struct MobileWorkspaceTitle: View {
    let name: String
    let showsMenu: Bool

    var body: some View {
        HStack(spacing: 9) {
            Text(name.prefix(1).uppercased())
                .font(.subheadline.bold())
                .foregroundStyle(Color(uiColor: .systemBackground))
                .frame(width: 32, height: 32)
                .background(MobileBrowserChromeTheme.lagoon, in: RoundedRectangle(cornerRadius: 9))
                .accessibilityHidden(true)
            Text(name).font(.headline).lineLimit(1).minimumScaleFactor(0.75)
            if showsMenu {
                Image(systemName: "chevron.down").font(.caption.bold())
            }
        }
        .foregroundStyle(.primary)
        .frame(minHeight: 44)
        .contentShape(Rectangle())
    }
}

/// A tab filter never enters web search or the browser's persisted history.
struct MobileTabNavigation: View {
    let spaces: [Workspace]
    @Binding var workspaceID: WorkspaceID?
    @Binding var query: String
    @Binding var isSearching: Bool
    @Binding var showsGrid: Bool
    @Binding var editing: EditMode
    let isPrivate: Bool
    let canEdit: Bool
    let ownsCancel: Bool
    let onReviewDuplicates: (() -> Void)?
    let onDone: () -> Void
    @FocusState private var focused: Bool
    @Environment(\.dynamicTypeSize) private var size
    @Environment(\.accessibilityVoiceOverEnabled) private var voiceOver

    var body: some View {
        HStack(spacing: 0) {
            if isSearching {
                Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                TextField(CompanionL10n.string("tabs.filter", fallback: "Search tabs"), text: $query)
                    .focused($focused)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .submitLabel(.search)
                    .onAppear { focused = true }
                    .accessibilityIdentifier("browser.tabs.search.field")
                icon("xmark.circle.fill", "action.cancel", "Cancel", "search.cancel") {
                    query = ""
                    isSearching = false
                }
            } else {
                title
                Spacer(minLength: 0)
                if !editing.isEditing {
                    icon("magnifyingglass", "tabs.filter", "Search tabs", "search") { isSearching = true }
                    if !size.isAccessibilitySize && !voiceOver {
                        icon(showsGrid ? "list.bullet" : "square.grid.2x2",
                             showsGrid ? "tabs.list" : "tabs.grid",
                             showsGrid ? "List" : "Grid", "layout") { showsGrid.toggle() }
                    }
                    if let onReviewDuplicates {
                        icon("rectangle.on.rectangle", "browser.tabs.duplicates", "Duplicate tabs", "duplicates",
                             action: onReviewDuplicates)
                    }
                }
                if canEdit || editing.isEditing {
                    icon(editing.isEditing ? "checkmark" : "slider.horizontal.3",
                         editing.isEditing ? "action.done" : "action.manage",
                         editing.isEditing ? "Done" : "Manage", "edit") {
                        editing = editing.isEditing ? .inactive : .active
                    }
                }
            }
            icon("xmark", "action.done", "Done", "done", action: onDone)
                .keyboardShortcut(ownsCancel ? .cancelAction : nil)
        }
        .padding(.leading, 14)
        .padding(.trailing, 6)
        .padding(.top, 8)
    }

    @ViewBuilder private var title: some View {
        let all = CompanionL10n.string("tabs.all", fallback: "All tabs")
        if isPrivate {
            Label(CompanionL10n.string("browser.tabs.private", fallback: "Private"), systemImage: "hand.raised.fill")
                .font(.headline).lineLimit(1)
        } else if spaces.isEmpty {
            MobileWorkspaceTitle(name: "Ahoi", showsMenu: false)
        } else {
            Menu {
                Button { workspaceID = nil } label: {
                    Label(all, systemImage: workspaceID == nil ? "checkmark" : "square.stack")
                }
                ForEach(spaces) { space in
                    Button { workspaceID = space.id } label: {
                        Label(space.name, systemImage: workspaceID == space.id
                              ? "checkmark" : MobileWorkspaceIconPolicy.systemName(for: space))
                    }
                }
            } label: {
                let name = spaces.first { $0.id == workspaceID }?.name ?? all
                if onReviewDuplicates != nil && !editing.isEditing {
                    HStack(spacing: 4) {
                        Text(name).font(.headline).lineLimit(1).minimumScaleFactor(0.75)
                        Image(systemName: "chevron.down").font(.caption.bold())
                    }.frame(minHeight: 44)
                } else {
                    MobileWorkspaceTitle(name: name, showsMenu: true)
                }
            }
            .accessibilityIdentifier("browser.tabs.workspace")
        }
    }

    private func icon(_ symbol: String, _ key: String, _ label: String, _ identifier: String,
                      action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 19, weight: .medium))
                .frame(width: 44, height: 44).contentShape(Rectangle())
        }
        .accessibilityLabel(CompanionL10n.string(key, fallback: label))
        .accessibilityIdentifier("browser.tabs." + identifier)
    }
}

struct MobileTabShelf: View {
    let isPrivate: Bool
    let onCreate: () -> Void
    let onPresent: (MobilePresentation) -> Void
    @Environment(\.dynamicTypeSize) private var size
    @Environment(\.accessibilityReduceTransparency) private var solid

    var body: some View {
        let layout = size.isAccessibilitySize ? AnyLayout(VStackLayout(spacing: 0)) : AnyLayout(HStackLayout(spacing: 4))
        layout {
            Button(action: onCreate) {
                Label(CompanionL10n.string(
                    isPrivate ? "browser.new_private_tab" : "browser.new_tab",
                    fallback: isPrivate ? "New Private Tab" : "New Tab"
                ), systemImage: "plus")
                .font(.body.weight(.semibold))
                .frame(maxWidth: .infinity, minHeight: 44)
                .contentShape(Rectangle())
            }
            .accessibilityIdentifier("browser.tabs.new")
            if !isPrivate {
                if !size.isAccessibilitySize { Divider().frame(height: 23) }
                HStack(spacing: 6) {
                    link(.library, "book", "library.title", "Library")
                    link(.history, "clock", "browser.history.title", "History")
                    link(.settings, "gearshape", "settings.title", "Settings")
                }
            }
        }
        .padding(.horizontal, 10).padding(.vertical, 5)
        .background(solid ? AnyShapeStyle(Color(uiColor: .secondarySystemBackground)) : AnyShapeStyle(.regularMaterial),
                    in: RoundedRectangle(cornerRadius: 26))
        .overlay { RoundedRectangle(cornerRadius: 26).stroke(.primary.opacity(0.10), lineWidth: 1) }
        .padding(.horizontal, 12).padding(.vertical, 6)
        .background(isPrivate ? MobileBrowserChromeTheme.privateBackground : MobileBrowserChromeTheme.mist,
                    ignoresSafeAreaEdges: .bottom)
    }

    private func link(_ route: MobilePresentation, _ symbol: String, _ key: String, _ label: String) -> some View {
        Button { onPresent(route) } label: {
            Image(systemName: symbol).font(.title3).frame(width: 44, height: 44).contentShape(Rectangle())
        }
        .accessibilityLabel(CompanionL10n.string(key, fallback: label))
        .accessibilityIdentifier("browser.tabs." + route.rawValue)
    }
}

/// Focus on open tabs without modifying the workspace's folder disclosure state.
struct MobileSidebarNavigation: View {
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceMotionOverride
    @Environment(\.dynamicTypeSize) private var type
    @Environment(\.layoutDirection) private var direction
    @Binding var tabsOnly: Bool
    let count: Int

    @MainActor static func hasFolders(_ model: CompanionAppModel, browser: MobileBrowserController) -> Bool {
        guard let tab = browser.selectedTab, tab.mode == .normal, let id = tab.workspaceID,
              !browser.isSeparatedWorkspace(id), model.snapshot.visibleWorkspaces.contains(where: { $0.id == id })
        else { return false }
        return model.snapshot.presentedTreeNodes.contains { $0.workspaceID == id && $0.kind == .folder }
    }

    var body: some View {
        HStack(spacing: 0) {
            destination(false, "folder", CompanionL10n.string("bookmark.folders", fallback: "Folders"))
            destination(true, "rectangle.on.rectangle", CompanionL10n.string("tabs.open", fallback: "Open tabs"))
        }
        .background {
            GeometryReader { proxy in
                let half = proxy.size.width / 2
                RoundedRectangle(cornerRadius: 13)
                    .fill(Color(uiColor: .secondarySystemGroupedBackground))
                    .shadow(color: .black.opacity(0.10), radius: 2, y: 1)
                    .padding(3).frame(width: half)
                    .offset(x: tabsOnly ? (direction == .leftToRight ? half : -half) : 0)
            }
            .animation((reduceMotionOverride ?? systemReduceMotion) ? nil : AhoiMotion.enter(), value: tabsOnly)
        }
        .background(.primary.opacity(0.06), in: RoundedRectangle(cornerRadius: 16))
        .padding(.horizontal, 16).padding(.bottom, 6)
        .background(MobileBrowserChromeTheme.mist)
    }

    private func destination(_ tabs: Bool, _ symbol: String, _ title: String) -> some View {
        Button {
            tabsOnly = tabs
        } label: {
            HStack(spacing: 5) {
                Image(systemName: symbol)
                if !type.isAccessibilitySize {
                    Text(title).lineLimit(1).minimumScaleFactor(0.78)
                }
                if tabs {
                    Text(count, format: .number).monospacedDigit().font(.caption.bold())
                        .padding(.horizontal, 5).padding(.vertical, 2)
                        .background(MobileBrowserChromeTheme.lagoon.opacity(0.12), in: Capsule())
                }
            }
            .font(.subheadline.weight(.medium))
            .foregroundStyle(tabsOnly == tabs ? MobileBrowserChromeTheme.lagoon : Color.primary)
            .frame(maxWidth: .infinity, minHeight: 44)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(title)
        .accessibilityValue(tabs ? String(count) : "")
        .accessibilityAddTraits(tabsOnly == tabs ? .isSelected : [])
        .accessibilityIdentifier(tabs ? "browser.sidebar.show-tabs" : "browser.sidebar.show-folders")
    }
}

extension MobileBrowserChromeTheme {
    static let activeTab = Color(red: 0.02, green: 0.335, blue: 0.327)
}

struct MobileTabModePicker: View {
    @Binding var selectedMode: MobileBrowsingMode

    var body: some View {
        Picker("", selection: $selectedMode) {
            Text(CompanionL10n.string("browser.tabs.normal", fallback: "Tabs")).tag(MobileBrowsingMode.normal)
            Text(CompanionL10n.string("browser.tabs.private", fallback: "Private")).tag(MobileBrowsingMode.privateBrowsing)
        }
        .pickerStyle(.segmented).labelsHidden()
        .accessibilityLabel(CompanionL10n.string("browser.tabs.mode", fallback: "Browsing mode"))
        .accessibilityIdentifier("browser.tabs.mode")
        .frame(minHeight: 44).padding(.horizontal, 18)
    }
}
