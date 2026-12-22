import SwiftUI

/// The same reference is available before setup and later in Settings.
/// It never changes the first-run claim or depends on a signed-in device.
struct MobileBrowserGuide: View {
    @State private var query = ""
    @State private var chapter = 0
    @Environment(\.horizontalSizeClass) private var width
    @Environment(\.dynamicTypeSize) private var textSize

    static var title: String { CompanionL10n.string("guide.title", fallback: "Ahoi Handbook") }

    private struct Entry: Identifiable {
        let id: String
        let label: String
        let detail: String
        var keys: String = ""
    }

    private var chapters: [(String, String)] {
        [
            ("sailboat", CompanionL10n.string("guide.start", fallback: "Start")),
            ("hand.draw", CompanionL10n.string("guide.gestures", fallback: "Gestures")),
            ("rectangle.stack", CompanionL10n.string("guide.organize", fallback: "Tabs")),
            ("doc.text", CompanionL10n.string("guide.tools", fallback: "Pages")),
            ("keyboard", CompanionL10n.string("guide.keys", fallback: "Keyboard"))
        ]
    }

    var body: some View {
        List {
            if search.isEmpty {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 5) {
                        ForEach(chapters.indices, id: \.self) { i in
                            let item = chapters[i]
                            Button { chapter = i } label: {
                                VStack(spacing: 6) {
                                    Image(systemName: item.0).font(.title3)
                                    Text(item.1).font(.caption.weight(.medium))
                                }
                                .padding(.horizontal, 5)
                                .frame(minWidth: width == .regular ? 86 : 57, minHeight: 68)
                                .background(MobileBrowserChromeTheme.lagoon.opacity(chapter == i ? 0.16 : 0.04),
                                            in: RoundedRectangle(cornerRadius: 16))
                            }
                            .buttonStyle(.plain)
                            .accessibilityAddTraits(chapter == i ? .isSelected : [])
                            .accessibilityIdentifier("guide.chapter.\(i)")
                        }
                    }
                }
                .listRowInsets(EdgeInsets())
                .listRowBackground(Color.clear)
            }

            ForEach(chapters.indices, id: \.self) { i in
                let rows = results(i)
                if !rows.isEmpty && (i == chapter || !search.isEmpty) {
                    Section(chapters[i].1) {
                        ForEach(rows) { row in
                            VStack(alignment: .leading, spacing: 6) {
                                let layout = textSize.isAccessibilitySize ? AnyLayout(VStackLayout(alignment: .leading))
                                    : AnyLayout(HStackLayout())
                                layout {
                                    Text(row.label).font(.body.weight(.medium))
                                    if !row.keys.isEmpty {
                                        if !textSize.isAccessibilitySize { Spacer() }
                                        Text(row.keys).font(.callout.monospaced())
                                            .padding(.horizontal, 8).padding(.vertical, 4)
                                            .background(.quaternary, in: RoundedRectangle(cornerRadius: 7))
                                    }
                                }
                                if !row.detail.isEmpty {
                                    Text(row.detail).font(.subheadline).foregroundStyle(.secondary)
                                }
                            }
                            .padding(.vertical, 5)
                            .accessibilityElement(children: .combine)
                            .accessibilityIdentifier("guide.entry.\(row.id)")
                        }
                    }
                }
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .navigationTitle(Self.title)
        .navigationBarTitleDisplayMode(.inline)
        .searchable(text: $query, placement: .navigationBarDrawer(displayMode: .always),
                    prompt: CompanionL10n.string("guide.search", fallback: "Find a feature or shortcut"))
        .overlay {
            if !search.isEmpty && chapters.indices.allSatisfy({ results($0).isEmpty }) {
                ContentUnavailableView.search(text: search)
            }
        }
    }

    private var search: String { query.trimmingCharacters(in: .whitespacesAndNewlines) }

    private func results(_ i: Int) -> [Entry] {
        entries(i).filter {
            search.isEmpty || [$0.label, $0.detail, $0.keys, chapters[i].1].joined(separator: " ").localizedStandardContains(search)
        }
    }

    private func entries(_ index: Int) -> [Entry] {
        switch index {
        case 0:
            [
                .init(id: "address", label: CompanionL10n.string("browser.new_tab", fallback: "New tab"),
                      detail: CompanionL10n.string("guide.address", fallback: "Tap + to type an address or search. Closing the window leaves your tabs as they were.")),
                .init(id: "commands", label: CompanionL10n.string("guide.commands", fallback: "Quick commands"),
                      detail: CompanionL10n.string("guide.commands.detail", fallback: "Type > for actions or @ to find a workspace. Try 12 km in m, paste a link or scan a QR code.")),
                .init(id: "privacy", label: CompanionL10n.string("guide.private", fallback: "Private browsing"),
                      detail: CompanionL10n.string("guide.private.detail", fallback: "Choose a private tab in the menu. Private pages stay out of shared tabs, history and project sessions.")),
                .init(id: "devices", label: CompanionL10n.string("guide.devices", fallback: "Your devices"),
                      detail: CompanionL10n.string("guide.devices.detail", fallback: "Set up sync in Settings. Device markers show activity elsewhere without switching tabs. Preview a passage in the page menu before sending it."))
            ]
        case 1:
            [
                .init(id: "sidebar", label: CompanionL10n.string("guide.sidebar", fallback: "Open the sidebar"),
                      detail: width == .regular
                      ? CompanionL10n.string("guide.sidebar.pad", fallback: "Use the sidebar button to make room for a page. Select a folder to expand its tabs.")
                      : CompanionL10n.string("guide.sidebar.phone", fallback: "Tap the sidebar button at the bottom. Drag up from that button to choose a nearby tab, or slide back to cancel.")),
                .init(id: "swipe", label: CompanionL10n.string("guide.swipe", fallback: "Switch tabs"),
                      detail: CompanionL10n.string("guide.swipe.detail", fallback: "Swipe across the address bar to preview a nearby tab. Release after the switch indicator appears.")),
                .init(id: "peek", label: CompanionL10n.string("guide.peek", fallback: "Link preview"),
                      detail: CompanionL10n.string("guide.peek.detail", fallback: "Swipe on the address above the preview. Swipe up to open, sideways for a background tab or down to dismiss.")),
                .init(id: "split", label: CompanionL10n.string("guide.split", fallback: "Split view"),
                      detail: width == .regular
                      ? CompanionL10n.string("guide.split.pad", fallback: "Open a synced two-page split. Tap a pane to control it. Dissolving a split affects all devices.")
                      : CompanionL10n.string("guide.split.phone", fallback: "Tap a title above a synced split or swipe along that strip. Your Mac keeps its layout."))
            ]
        case 2:
            [
                .init(id: "folders", label: CompanionL10n.string("root.workspaces", fallback: "Workspaces"),
                      detail: CompanionL10n.string("guide.folders.detail", fallback: "Use the sidebar to switch workspaces. Drag a saved tab onto a folder to move it.")),
                .init(id: "projects", label: CompanionL10n.string("guide.projects", fallback: "Project sessions"),
                      detail: CompanionL10n.string("guide.projects.detail", fallback: "Save a set of normal tabs in the tab list. Reopen it later on this device.")),
                .init(id: "order", label: CompanionL10n.string("guide.order", fallback: "Tidy up tabs"),
                      detail: CompanionL10n.string("guide.order.detail", fallback: "Review duplicates before closing them. Use a tab’s menu to put it aside for later or open the archive."))
            ]
        case 3:
            [
                .init(id: "read", label: CompanionL10n.string("browser.reader", fallback: "Reader"),
                      detail: CompanionL10n.string("guide.reader.detail", fallback: "Open Reader from the page menu. Adjust type and line width, listen to an article or look up a word.")),
                .init(id: "save", label: CompanionL10n.string("browser.tools.capture", fallback: "Offline Pages & Screenshots"),
                      detail: CompanionL10n.string("guide.capture.detail", fallback: "Save a static PDF to read offline. To share an image instead, capture the page or visible area, crop it and draw on it.")),
                .init(id: "compare", label: CompanionL10n.string("browser.tools.inspect", fallback: "Compare & Hide Elements"),
                      detail: CompanionL10n.string("guide.inspect.detail", fallback: "Select text on a page, then open the page tools to compare or hide its section. You can undo hiding there.")),
                .init(id: "permissions", label: CompanionL10n.string("guide.site", fallback: "Site settings"),
                      detail: CompanionL10n.string("guide.site.detail", fallback: "Change text size or block camera and microphone access for the current site. Removing a block still requires permission."))
            ]
        default: keyboard
        }
    }

    private var keyboard: [Entry] {
        [
            .init(id: "new", label: CompanionL10n.string("browser.new_tab", fallback: "New tab"), detail: "", keys: "⌘T"),
            .init(id: "location", label: CompanionL10n.string("guide.location", fallback: "Address and search"), detail: "", keys: "⌘L"),
            .init(id: "incognito", label: CompanionL10n.string("browser.new_private_tab", fallback: "New private tab"), detail: "", keys: "⇧⌘N"),
            .init(id: "close", label: CompanionL10n.string("browser.close_tab", fallback: "Close tab"), detail: "", keys: "⌘W"),
            .init(id: "restore", label: CompanionL10n.string("browser.undo_close_tab", fallback: "Reopen closed tab"), detail: "", keys: "⇧⌘T"),
            .init(id: "tabs", label: CompanionL10n.string("browser.tabs.title", fallback: "Tabs"), detail: "", keys: "⇧⌘\\"),
            .init(id: "next", label: CompanionL10n.string("browser.tabs.next", fallback: "Next tab"), detail: "", keys: "⌃ Tab"),
            .init(id: "previous", label: CompanionL10n.string("browser.tabs.previous", fallback: "Previous tab"), detail: "", keys: "⇧⌃ Tab"),
            .init(id: "index", label: CompanionL10n.string("guide.number", fallback: "Select tab by position"), detail: "", keys: "⌘1–9"),
            .init(id: "history", label: CompanionL10n.string("guide.history", fallback: "Back / forward"), detail: "", keys: "⌘[ / ⌘]"),
            .init(id: "reload", label: CompanionL10n.string("browser.reload", fallback: "Reload"), detail: "", keys: "⌘R"),
            .init(id: "find", label: CompanionL10n.string("browser.find", fallback: "Find on Page"), detail: "", keys: "⌘F"),
            .init(id: "toggle", label: CompanionL10n.string("guide.toggle", fallback: "Toggle sidebar"), detail: "", keys: "⌃⌘S"),
            .init(id: "workspace", label: CompanionL10n.string("guide.workspace", fallback: "Previous / next workspace"), detail: "", keys: "⌃⌘[ / ⌃⌘]"),
            .init(id: "escape", label: CompanionL10n.string("guide.escape", fallback: "Dismiss"), detail: "", keys: "Esc")
        ]
    }
}
