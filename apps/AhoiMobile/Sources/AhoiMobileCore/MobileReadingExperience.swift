import AVFoundation
import SwiftUI
import UIKit

enum MobileReadingPrivacyPolicy {
    static func allowsPersistentActions(isPrivate: Bool) -> Bool {
        !isPrivate
    }
}

private enum MobileReadingWidth: String, CaseIterable {
    case narrow
    case comfortable
    case wide

    var maximumWidth: CGFloat {
        switch self {
        case .narrow: 520
        case .comfortable: 680
        case .wide: 900
        }
    }
}

private enum MobileReadingTypeface: String, CaseIterable {
    case system
    case serif

    var design: Font.Design {
        self == .serif ? .serif : .default
    }
}

@MainActor
final class MobileLocalSpeechController: NSObject, ObservableObject, AVSpeechSynthesizerDelegate {
    @Published private(set) var isSpeaking = false
    @Published private(set) var isPaused = false
    @Published private(set) var currentSection = 0

    private let synthesizer = AVSpeechSynthesizer()
    private var paragraphs: [String] = []
    private var currentUtterance: AVSpeechUtterance?

    override init() {
        super.init()
        synthesizer.delegate = self
    }

    func start(paragraphs: [String], at section: Int) {
        stopForReplacement()
        self.paragraphs = paragraphs
        currentSection = max(0, min(section, max(paragraphs.count - 1, 0)))
        speakCurrentSection()
    }

    func togglePause() {
        if isPaused {
            isPaused = !synthesizer.continueSpeaking()
        } else if isSpeaking {
            isPaused = synthesizer.pauseSpeaking(at: .word)
        }
    }

    func stop() {
        currentUtterance = nil
        synthesizer.stopSpeaking(at: .immediate)
        isSpeaking = false
        isPaused = false
    }

    func move(by offset: Int) {
        guard !paragraphs.isEmpty else { return }
        currentSection = max(0, min(currentSection + offset, paragraphs.count - 1))
        stopForReplacement()
        speakCurrentSection()
    }

    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didFinish utterance: AVSpeechUtterance) {
        let identifier = ObjectIdentifier(utterance)
        Task { @MainActor [weak self] in self?.completed(identifier, advance: true) }
    }

    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didCancel utterance: AVSpeechUtterance) {
        let identifier = ObjectIdentifier(utterance)
        Task { @MainActor [weak self] in self?.completed(identifier, advance: false) }
    }

    private func completed(_ identifier: ObjectIdentifier, advance: Bool) {
        guard currentUtterance.map(ObjectIdentifier.init) == identifier else { return }
        currentUtterance = nil
        isSpeaking = false
        isPaused = false
        guard advance, currentSection + 1 < paragraphs.count else { return }
        currentSection += 1
        speakCurrentSection()
    }

    private func stopForReplacement() { stop() }

    private func speakCurrentSection() {
        guard paragraphs.indices.contains(currentSection) else { return }
        let utterance = AVSpeechUtterance(string: paragraphs[currentSection])
        utterance.voice = AVSpeechSynthesisVoice(language: Locale.current.identifier)
        utterance.rate = AVSpeechUtteranceDefaultSpeechRate
        isSpeaking = true
        isPaused = false
        currentUtterance = utterance
        synthesizer.speak(utterance)
    }
}

struct MobileReadingExperienceView: View {
    let article: MobileReaderArticle
    let isPrivate: Bool
    let onReturn: () -> Void
    let onBookmark: () -> Void

    @AppStorage("ahoi.mobile.reader.font-scale") private var fontScale = 1.0
    @AppStorage("ahoi.mobile.reader.width") private var widthRaw = MobileReadingWidth.comfortable.rawValue
    @AppStorage("ahoi.mobile.reader.typeface") private var typefaceRaw = MobileReadingTypeface.system.rawValue
    @State private var privateFontScale = 1.0
    @State private var privateWidthRaw = MobileReadingWidth.comfortable.rawValue
    @State private var privateTypefaceRaw = MobileReadingTypeface.system.rawValue
    @StateObject private var speech = MobileLocalSpeechController()
    @State private var currentSection = 0
    @State private var showSettings = false
    @State private var dictionaryTerm = ""
    @State private var dictionaryRequest: MobileReadingDictionaryRequest?

    init(
        article: MobileReaderArticle,
        isPrivate: Bool,
        onReturn: @escaping () -> Void,
        onBookmark: @escaping () -> Void = {}
    ) {
        self.article = article
        self.isPrivate = isPrivate
        self.onReturn = onReturn
        self.onBookmark = onBookmark
    }

    var body: some View {
        NavigationStack {
            ScrollViewReader { proxy in
                ScrollView {
                    VStack(alignment: .leading, spacing: 20) {
                        Text(verbatim: article.origin)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        Text(verbatim: article.title)
                            .font(.system(size: 30 * readingFontScale, weight: .bold, design: typeface.design))
                            .accessibilityAddTraits(.isHeader)
                        ForEach(article.paragraphs.indices, id: \.self) { index in
                            Text(verbatim: article.paragraphs[index])
                                .font(.system(size: 18 * readingFontScale, design: typeface.design))
                                .lineSpacing(7 * readingFontScale)
                                .selectableText(isPrivate: isPrivate)
                                .id(index)
                                .background(sectionPosition(index))
                        }
                    }
                    .frame(maxWidth: width.maximumWidth, alignment: .leading)
                    .padding(24)
                    .frame(maxWidth: .infinity)
                }
                .coordinateSpace(name: "mobile-reader-scroll")
                .onPreferenceChange(MobileReadingSectionOffsetKey.self) { positions in
                    guard let section = positions.filter({ $0.value <= 72 }).map(\.key).max() else { return }
                    currentSection = section
                }
                .safeAreaInset(edge: .bottom) {
                    if speech.isSpeaking || speech.isPaused {
                        playbackBar
                    }
                }
                .toolbar {
                    ToolbarItemGroup(placement: .topBarTrailing) {
                        Button(action: onBookmark) {
                            Label(
                                CompanionL10n.string("browser.reader.bookmark", fallback: "Bookmark"),
                                systemImage: "bookmark"
                            )
                        }
                        .disabled(!allowsPersistentActions)
                        .accessibilityIdentifier("browser.reader.bookmark")

                        Button { showSettings = true } label: {
                            Label(
                                CompanionL10n.string("browser.reader.settings", fallback: "Reading Settings"),
                                systemImage: "textformat.size"
                            )
                        }
                        .accessibilityIdentifier("browser.reader.settings")
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        Button(
                            CompanionL10n.string("browser.reader.return", fallback: "Back to Page"),
                            action: onReturn
                        )
                        .accessibilityIdentifier("browser.reader.return")
                    }
                }
                .onChange(of: speech.currentSection) { _, section in
                    currentSection = section
                    withAnimation(.easeOut(duration: 0.18)) {
                        proxy.scrollTo(section, anchor: .top)
                    }
                }
                .sheet(isPresented: $showSettings) {
                    readingSettings(proxy: proxy)
                }
            }
            .navigationTitle(CompanionL10n.string("browser.reader", fallback: "Reader"))
            .navigationBarTitleDisplayMode(.inline)
        }
        .sheet(item: $dictionaryRequest) { request in
            MobileReadingDictionaryView(term: request.term)
        }
        .onDisappear { speech.stop() }
        .accessibilityIdentifier("browser.reader.content")
    }

    private var width: MobileReadingWidth {
        MobileReadingWidth(rawValue: isPrivate ? privateWidthRaw : widthRaw) ?? .comfortable
    }

    private var typeface: MobileReadingTypeface {
        MobileReadingTypeface(rawValue: isPrivate ? privateTypefaceRaw : typefaceRaw) ?? .system
    }

    private var readingFontScale: Double { isPrivate ? privateFontScale : fontScale }

    private var allowsPersistentActions: Bool {
        MobileReadingPrivacyPolicy.allowsPersistentActions(isPrivate: isPrivate)
    }

    private var progress: Double {
        guard article.paragraphs.count > 1 else { return 1 }
        return Double(currentSection) / Double(article.paragraphs.count - 1)
    }

    private var currentText: String {
        article.paragraphs.indices.contains(currentSection) ? article.paragraphs[currentSection] : article.title
    }

    private var playbackBar: some View {
        HStack(spacing: 20) {
            Button { speech.stop() } label: {
                Label(CompanionL10n.string("action.close", fallback: "Close"), systemImage: "xmark")
            }
            Button { speech.move(by: -1) } label: {
                Image(systemName: "gobackward.15")
            }
            Button { speech.togglePause() } label: {
                Image(systemName: speech.isPaused ? "play.fill" : "pause.fill")
            }
            Button { speech.move(by: 1) } label: {
                Image(systemName: "goforward.15")
            }
            Text(CompanionL10n.string("browser.reader.local_audio", fallback: "On this device"))
                .font(.caption)
                .foregroundStyle(.secondary)
            Spacer()
        }
        .padding(.horizontal, 20)
        .padding(.vertical, 12)
        .background(.regularMaterial)
        .accessibilityIdentifier("browser.reader.local-speech")
    }

    @ViewBuilder
    private func readingSettings(proxy: ScrollViewProxy) -> some View {
        NavigationStack {
            Form {
                Section(CompanionL10n.string("browser.reader.font", fallback: "Font")) {
                    Picker("", selection: typefaceBinding) {
                        Text(CompanionL10n.string("browser.reader.font.system", fallback: "SF Pro"))
                            .tag(MobileReadingTypeface.system.rawValue)
                        Text(CompanionL10n.string("browser.reader.font.serif", fallback: "Serif"))
                            .tag(MobileReadingTypeface.serif.rawValue)
                    }
                    Slider(value: fontScaleBinding, in: 0.8...1.45, step: 0.05) {
                        Text(CompanionL10n.string("browser.reader.font_size", fallback: "Text size"))
                    }
                }
                Section(CompanionL10n.string("browser.reader.width", fallback: "Reading width")) {
                    Picker("", selection: widthBinding) {
                        ForEach(MobileReadingWidth.allCases, id: \.rawValue) { option in
                            Image(systemName: widthIcon(option)).tag(option.rawValue)
                        }
                    }
                    .pickerStyle(.segmented)
                }
                Section(CompanionL10n.string("browser.reader.position", fallback: "Reading position")) {
                    ProgressView(value: progress)
                    Text(CompanionL10n.format(
                        "browser.reader.position_value",
                        fallback: "%d%% read",
                        Int((progress * 100).rounded())
                    ))
                    HStack {
                        Button { moveSection(by: -1, proxy: proxy) } label: {
                            Label(CompanionL10n.string("action.previous", fallback: "Previous"), systemImage: "chevron.up")
                        }
                        .disabled(currentSection == 0)
                        Spacer()
                        Button { moveSection(by: 1, proxy: proxy) } label: {
                            Label(CompanionL10n.string("action.next", fallback: "Next"), systemImage: "chevron.down")
                        }
                        .disabled(currentSection + 1 >= article.paragraphs.count)
                    }
                }
                Section {
                    Button { speech.start(paragraphs: article.paragraphs, at: currentSection) } label: {
                        Label(CompanionL10n.string("browser.reader.speak", fallback: "Read aloud"), systemImage: "speaker.wave.2")
                    }
                    .disabled(!allowsPersistentActions)
                    Button { MobilePasteboard.copy(currentText, isPrivate: isPrivate) } label: {
                        Label(CompanionL10n.string("action.copy", fallback: "Copy"), systemImage: "doc.on.doc")
                    }
                    TextField(
                        CompanionL10n.string("browser.reader.dictionary.term", fallback: "Selected word"),
                        text: $dictionaryTerm
                    )
                    .textInputAutocapitalization(.never)
                    Button {
                        dictionaryRequest = .init(
                            term: dictionaryTerm.trimmingCharacters(in: .whitespacesAndNewlines)
                        )
                    } label: {
                        Label(CompanionL10n.string("browser.reader.lookup", fallback: "Look up"), systemImage: "book.closed")
                    }
                    .disabled(!allowsPersistentActions || dictionaryTerm.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                }
            }
            .navigationTitle(CompanionL10n.string("browser.reader.settings", fallback: "Reading Settings"))
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("action.done", fallback: "Done")) { showSettings = false }
                }
            }
        }
        .presentationDetents([.medium])
    }

    private func moveSection(by offset: Int, proxy: ScrollViewProxy) {
        let destination = max(0, min(currentSection + offset, article.paragraphs.count - 1))
        currentSection = destination
        withAnimation(.easeOut(duration: 0.18)) { proxy.scrollTo(destination, anchor: .top) }
    }

    private func widthIcon(_ width: MobileReadingWidth) -> String {
        switch width {
        case .narrow: "rectangle.center.inset.filled"
        case .comfortable: "rectangle.inset.filled"
        case .wide: "rectangle.fill"
        }
    }

    private var fontScaleBinding: Binding<Double> {
        isPrivate ? $privateFontScale : $fontScale
    }

    private var widthBinding: Binding<String> {
        isPrivate ? $privateWidthRaw : $widthRaw
    }

    private var typefaceBinding: Binding<String> {
        isPrivate ? $privateTypefaceRaw : $typefaceRaw
    }

    private func sectionPosition(_ index: Int) -> some View {
        GeometryReader { proxy in
            Color.clear.preference(
                key: MobileReadingSectionOffsetKey.self,
                value: [index: proxy.frame(in: .named("mobile-reader-scroll")).minY]
            )
        }
    }
}

private struct MobileReadingDictionaryRequest: Identifiable {
    let id = UUID()
    let term: String
}

private struct MobileReadingDictionaryView: UIViewControllerRepresentable {
    let term: String

    func makeUIViewController(context: Context) -> UIReferenceLibraryViewController {
        UIReferenceLibraryViewController(term: term)
    }

    func updateUIViewController(_ viewController: UIReferenceLibraryViewController, context: Context) {}
}

private struct MobileReadingSectionOffsetKey: PreferenceKey {
    static let defaultValue: [Int: CGFloat] = [:]

    static func reduce(value: inout [Int: CGFloat], nextValue: () -> [Int: CGFloat]) {
        value.merge(nextValue(), uniquingKeysWith: { _, latest in latest })
    }
}
